#pragma once
// D89: the tool layer on a headless session, the MCP server through the real clef-mcp executable, the provider
// adapters against recorded responses and the agent loop with a scripted transport. No network, no Keychain.
#include "Assistant.h"
#include "McpServer.h"
#include "AssistantPanel.h"

namespace composer
{
namespace assistantChecks
{
inline juce::var json(const juce::String& text)
{
    juce::var value;
    require(juce::JSON::parse(text, value).wasOk(), "D89: test JSON parses");
    return value;
}
inline ToolLayer::Outcome call(ToolLayer& tools, const juce::String& name, const juce::String& arguments = "{}")
{
    std::optional<ToolLayer::Outcome> outcome;
    tools.call(name, json(arguments), "test", [&](ToolLayer::Outcome result) { outcome = std::move(result); });
    require(outcome.has_value(), "D89: the call answers");
    return *outcome;
}
inline ToolLayer::Outcome succeed(ToolLayer& tools, const juce::String& name, const juce::String& arguments = "{}")
{
    const auto outcome = call(tools, name, arguments);
    if (!outcome.ok) throw std::runtime_error(("D89: " + name + " failed: " + outcome.summary).toStdString());
    return outcome;
}
inline void pumpUntil(const std::function<bool()>& condition, const char* message)
{
    for (int i = 0; i < 500 && !condition(); ++i) juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(condition(), message);
}
}

inline void checkAssistantTools(const juce::File& directory)
{
    using namespace assistantChecks;
    ProjectSession session(directory.getChildFile("AssistantTools"));
    require(session.newComposition(false).wasOk(), "D89: an empty composition");
    ToolLayer tools(session, nullptr);

    // ---- One undo step per call, stable identities ------------------------------------------
    const auto made = succeed(tools, "create_tracks", R"({"type":"midi","name":"Strings","count":3,"colour":"#336a64"})");
    require(made.data["tracks"].size() == 3 && made.undoName == "AI: add tracks", "D89: three tracks, one named step");
    const auto first = made.data["tracks"][0]["id"].toString(), second = made.data["tracks"][1]["id"].toString(),
               third = made.data["tracks"][2]["id"].toString();
    require(first.isNotEmpty() && first != second, "D89: tracks are named by id");
    const auto folderMade = succeed(tools, "create_folder", juce::String(R"({"name":"Strings","tracks":["A","B","C"]})")
                                    .replace("\"A\"", first.quoted()).replace("\"B\"", second.quoted()).replace("\"C\"", third.quoted()));
    require(session.folders().size() == 1, "D89: a folder");
    const auto part = succeed(tools, "create_part", R"({"track":")" + first + R"(","start":"1.1","length_beats":16,"name":"Melody"})");
    const auto partID = part.data["id"].toString();
    require(part.data["name"].toString() == "Melody" && part.undoName == "AI: new part", "D89: a named part in one step");
    require(session.parts().size() == 1, "D89: one part");
    require(session.undo() && session.parts().empty(), "D89: one undo takes the part and its name");
    require(session.redoDescription() == "AI: new part" && session.redo() && session.parts().size() == 1
            && session.parts().front().name == "Melody", "D89: one redo brings both back");

    succeed(tools, "add_notes", R"({"part":")" + partID + R"(","notes":[{"pitch":62,"start":"1.1","length_beats":4},{"pitch":65,"start":"2.1","length_beats":4,"velocity":60}]})");
    auto read = succeed(tools, "get_part", R"({"part":")" + partID + R"("})");
    require(read.data["notes"].size() == 2 && read.data["notes"][1]["start"].toString() == "2.1.000"
            && read.data["notes"][0]["note"].toString().isNotEmpty(), "D89: notes in bars with names");
    succeed(tools, "edit_notes", R"({"part":")" + partID + R"(","notes":[{"pitch":65,"start":"2.1","new_pitch":69}]})");
    require(session.notes(session.parts().front().identity)[1].value.pitch == 69, "D89: the note moved");
    succeed(tools, "delete_notes", R"({"part":")" + partID + R"(","notes":[{"pitch":69,"start":"2.1"}]})");
    require(session.notes(session.parts().front().identity).size() == 1, "D89: the note is gone");
    require(session.undo() && session.notes(session.parts().front().identity).size() == 2, "D89: and one undo restores it");

    succeed(tools, "write_chords", R"({"chords":[{"start":"1.1","end":"2.1","chord":"Dm"},{"start":"2.1","end":"3.1","chord":"Bb"}]})");
    require(session.chords().size() == 2 && session.undo() && session.chords().empty() && session.redo(), "D89: chords are one step");
    succeed(tools, "set_tempo", R"({"bpm":72})");
    require(std::abs(session.tempo() - 72) < 0.01, "D89: tempo");
    succeed(tools, "set_meter", R"({"position":"5.1","numerator":3,"denominator":4})");
    succeed(tools, "add_marker", R"({"name":"Theme","start":"1.1"})");
    require(session.markers().size() == 1 && session.markers().front().name == "Theme", "D89: a marker");
    require(session.undo() && session.markers().empty(), "D89: marker and name are one step");

    // ---- Mixer and automation ---------------------------------------------------------------
    succeed(tools, "set_mixer", R"({"track":")" + first + R"(","volume_db":-6,"pan":-0.5,"mute":true})");
    require(std::abs(session.trackGainDb(session.trackIdentity(0)) + 6) < 0.1 && session.trackMuted(session.trackIdentity(0)), "D89: mixer");
    require(session.undo() && !session.trackMuted(session.trackIdentity(0)) && std::abs(session.trackGainDb(session.trackIdentity(0))) < 0.1,
            "D89: three settings, one undo");
    // Undo and redo of a fader, a pan never set before and a width, without touching the history from inside them.
    require(session.redo() && std::abs(session.trackPan(session.trackIdentity(0)) + 0.5) < 0.001
            && std::abs(session.trackGainDb(session.trackIdentity(0)) + 6) < 0.1 && session.undo() && session.redo() && session.undo()
            && std::abs(session.trackPan(session.trackIdentity(0))) < 0.001 && session.canRedo(), "D89: pan and gain follow undo and redo");
    require(session.setTrackWidth(session.trackIdentity(1), 0.25).wasOk() && session.setTrackWidth(session.trackIdentity(1), 0.5).wasOk()
            && session.undo() && std::abs(session.trackWidth(session.trackIdentity(1)) - 0.25) < 0.001 && session.redo()
            && std::abs(session.trackWidth(session.trackIdentity(1)) - 0.5) < 0.001 && session.undo() && session.undo(), "D89: width follows too");
    const auto fx = succeed(tools, "create_tracks", R"({"type":"fx","name":"Hall"})").data["tracks"][0]["id"].toString();
    succeed(tools, "set_send", R"({"track":")" + first + R"(","destination":")" + fx + R"(","level_db":-12})");
    require(session.sends(session.trackIdentity(0)).size() == 1, "D89: a send");
    succeed(tools, "write_automation", R"({"track":")" + first + R"(","parameter":"channel/volume","points":[{"position":"1.1","value":0.5},{"position":"3.1","value":0.8}]})");
    require(session.automationPoints(session.trackIdentity(0), "channel/volume").size() == 2, "D89: automation points");
    require(session.undo() && session.automationPoints(session.trackIdentity(0), "channel/volume").empty(), "D89: lane and points are one step");

    // A change made at once after an undone step is never taken for that step.
    for (int i = 0; i < 50; ++i)
    {
        succeed(tools, "set_mixer", R"({"track":")" + first + R"(","volume_db":-3})");
        require(session.undo() && session.setTrackWidth(session.trackIdentity(0), 0.25).wasOk()
                && session.setTrackWidth(session.trackIdentity(0), 0.5).wasOk() && session.undo()
                && std::abs(session.trackWidth(session.trackIdentity(0)) - 0.25) < 0.001 && session.undo(), "D89: one undo, one user step");
    }

    // ---- A failing call leaves nothing -------------------------------------------------------
    const auto history = session.undoDescription();
    require(!call(tools, "add_notes", R"({"part":")" + partID + R"(","notes":[{"pitch":200,"start":"1.1","length_beats":1}]})").ok
            && !call(tools, "create_tracks", R"({"type":"banjo"})").ok && !call(tools, "rename", R"({"name":"x","track":"nope"})").ok
            && session.undoDescription() == history, "D89: refused calls change nothing");

    // ---- Confirmations -----------------------------------------------------------------------
    const auto trackCount = session.trackNames().size();
    require(!call(tools, "delete_tracks", R"({"tracks":[")" + third + R"("]})").ok && session.trackNames().size() == trackCount,
            "D89: without a confirmation nothing is deleted");
    std::optional<ToolLayer::Question> asked;
    bool allow = false;
    tools.confirm = [&](const ToolLayer::Question& question, ToolLayer::Answer answer) { asked = question; answer(allow, {}); };
    require(!call(tools, "delete_tracks", R"({"tracks":[")" + third + R"("]})").ok && asked && asked->destructive
            && asked->heading.contains("Delete the track") && session.trackNames().size() == trackCount, "D89: refusing keeps the track");
    asked.reset();
    require(!call(tools, "render", "{}").ok && asked && asked->path != juce::File() && !asked->path.exists(), "D89: a refused render writes nothing");
    allow = true;
    succeed(tools, "delete_tracks", R"({"tracks":[")" + third + R"("]})");
    require(session.trackNames().size() == trackCount - 1 && session.undo() && session.trackNames().size() == trackCount,
            "D89: allowed, and undone in one step");

    // ---- FX rack with an installed plugin ----------------------------------------------------
    {
        const auto previous = SidechainChecks::installEffect();
        juce::PluginDescription description;
        SidechainChecks::SidechainEffect().fillInPluginDescription(description);
        tracktion::Engine::getEngines()[0]->getPluginManager().knownPluginList.addType(description);
        const auto bus = succeed(tools, "folder_to_bus", R"({"folder":")" + session.folders().front().id + R"("})").data["bus"].toString();
        const auto rack = succeed(tools, "create_rack", R"({"track":")" + bus + R"("})").data["id"].toString();
        const auto inserted = succeed(tools, "add_rack_plugin", R"({"rack":")" + rack + R"(","plugin":")" + description.name + R"("})");
        const auto node = inserted.data["node"].toString();
        const auto wired = [&](const juce::String& from, const juce::String& to)
        {
            const auto current = *session.rack(rack);
            for (const auto& cable : current.cables) if (!cable.midi && cable.source == from && cable.dest == to) return true;
            return false;
        };
        require(wired("in", node) && wired(node, "out") && !wired("in", "out"), "D89: the plugin sits in series");
        require(session.undo() && static_cast<int>(session.rack(rack)->nodes.size()) < inserted.data["rack"]["nodes"].size() && session.rack(rack)->cables.empty(),
                "D89: insert and wiring are one step");
        require(session.redo(), "D89: redo the insert");
        succeed(tools, "set_rack_bypass", R"({"rack":")" + rack + R"(","node":")" + node + R"(","bypassed":true})");
        succeed(tools, "remove_rack_plugin", R"({"rack":")" + rack + R"(","node":")" + node + R"("})");
        require(wired("in", "out"), "D89: removing the plugin joins the series again");
        require(!call(tools, "add_rack_plugin", R"({"rack":")" + rack + R"(","plugin":"Valhalla Room"})").ok, "D89: only installed plugins");
        tracktion::Engine::getEngines()[0]->getPluginManager().knownPluginList.removeType(description);
    }

    // ---- Instruments ---------------------------------------------------------------------------
    {
        auto& manager = tracktion::Engine::getEngines()[0]->getPluginManager();
        const auto previous = manager.createPluginInstance;
        manager.createPluginInstance = [](const juce::PluginDescription& wanted, double, int, juce::String&)
            -> std::unique_ptr<juce::AudioPluginInstance>
        { return wanted.name == "D08 test instrument" ? std::make_unique<HeldNoteInstrument>() : nullptr; };
        juce::PluginDescription description;
        HeldNoteInstrument().fillInPluginDescription(description);
        manager.knownPluginList.addType(description);
        require(session.setOpenPluginOnLoad(false).wasOk(), "D89: no editor window");
        const auto load = R"({"track":")" + second + R"(","plugin":")" + description.name + R"("})";
        const auto hosted = [&]
        {
            for (int i = 0; i < session.trackNames().size(); ++i)
                if (const auto identity = session.trackIdentity(i); identity[tracktion::IDs::id].toString() == second)
                    return session.instrumentPluginIdentifier(identity).isNotEmpty();
            return false;
        };
        const auto loaded = succeed(tools, "load_instrument", load);
        require(hosted() && loaded.undoName == "AI: load instrument" && session.undoDescription() == loaded.undoName, "D89: an instrument in one step");
        require(session.undo() && !hosted() && session.redo() && hosted(), "D89: and it undoes");
        std::optional<ToolLayer::Question> replaced;
        const auto before = tools.confirm;
        tools.confirm = [&](const ToolLayer::Question& question, ToolLayer::Answer answer) { replaced = question; answer(false, {}); };
        require(!call(tools, "load_instrument", load).ok && replaced && replaced->destructive, "D89: replacing an instrument asks");
        tools.confirm = before;
        manager.knownPluginList.removeType(description);
        manager.createPluginInstance = previous;
    }

    // ---- Reads ---------------------------------------------------------------------------------
    for (const auto* name : { "get_project", "get_tracks", "get_parts", "get_mixer", "list_plugins" }) succeed(tools, name);
    succeed(tools, "get_automation", R"({"track":")" + first + R"("})");
    succeed(tools, "get_racks", R"({"track":")" + first + R"("})");
}

inline void checkAssistantCommands(const juce::File& directory)
{
    using namespace assistantChecks;
    ProjectSession session(directory.getChildFile("AssistantCommands"));
    require(session.newComposition(false).wasOk(), "D89: an empty composition");
    Commands commands(directory.getChildFile("AssistantKeys.xml"));
    int ran = 0, destroyed = 0;
    bool available = false;
    commands.initialise({ { command::addTrack, "Add MIDI track", "Track", "Add a track", {}, [&] { ++ran; }, {} },
                          { command::addPart, "Add part", "Part", "Add a part", {}, [&] { ++ran; }, [&] { return available; } },
                          { command::deleteSelection, "Delete selection", "Edit", "Delete what is selected", {}, [&] { ++destroyed; }, {} },
                          { command::record, "Record", "Transport", "Record", {}, [&] { ++ran; }, {} },
                          { command::toggleMcpServer, "MCP server on or off", "Assistant", "MCP", {}, [&] { ++ran; }, {} } });
    ToolLayer tools(session, &commands);
    const auto listed = succeed(tools, "list_commands").data["commands"];
    require(listed.size() == 3, "D89: recording and the AI's own switches are not exposed");
    succeed(tools, "run_command", R"({"command":"Add MIDI track"})");
    require(ran == 1, "D89: a command runs by name");
    require(!call(tools, "run_command", R"({"command":"Add part"})").ok && !call(tools, "run_command", R"({"command":"Record"})").ok
            && !call(tools, "run_command", R"({"command":"MCP server on or off"})").ok && ran == 1, "D89: unavailable and hidden commands are refused");
    require(!call(tools, "run_command", R"({"command":"Delete selection"})").ok && destroyed == 0, "D89: a destructive command asks first");
    tools.confirm = [](const ToolLayer::Question& question, ToolLayer::Answer answer) { answer(question.destructive, {}); };
    succeed(tools, "run_command", R"({"command":"Delete selection"})");
    require(destroyed == 1, "D89: allowed, it runs");
}

inline void checkAssistantMcp(const juce::File& directory, const juce::File& bridge)
{
    using namespace assistantChecks;
    require(bridge.existsAsFile(), "D89: clef-mcp is built");
    ProjectSession session(directory.getChildFile("AssistantMcp"));
    require(session.newComposition(false).wasOk(), "D89: an empty composition");
    ToolLayer tools(session, nullptr);
    const auto support = directory.getChildFile("AssistantMcpSupport");
    McpServer server(tools, support);
    require(server.start().wasOk(), "D89: the server listens");
    const auto endpoint = McpServer::endpointFile(support);
    require(endpoint.existsAsFile(), "D89: the endpoint file is written");
   #if ! JUCE_WINDOWS
    struct stat information {};
    require(::stat(endpoint.getFullPathName().toRawUTF8(), &information) == 0 && (information.st_mode & 0777) == 0600, "D89: readable by the user only");
   #endif
    juce::String seenClient;
    server.onCall = [&](const juce::String& client, const juce::String&, const ToolLayer::Outcome&) { seenClient = client; };

    // Runs clef-mcp on the given requests and returns its replies, one per line.
    const auto exchange = [&](const juce::File& endpointFile, const juce::String& requests)
    {
        const auto input = directory.getChildFile("mcp-input.jsonl"), output = directory.getChildFile("mcp-output.jsonl");
        require(input.replaceWithText(requests), "D89: write the requests");
        output.deleteFile();
        juce::ChildProcess process;
        const auto script = "CLEF_MCP_ENDPOINT='" + endpointFile.getFullPathName() + "' '" + bridge.getFullPathName() + "' < '"
                            + input.getFullPathName() + "' > '" + output.getFullPathName() + "'";
        require(process.start(juce::StringArray { "/bin/sh", "-c", script }), "D89: start clef-mcp");
        pumpUntil([&] { return !process.isRunning(); }, "D89: clef-mcp ends with its input");
        auto lines = juce::StringArray::fromLines(output.loadFileAsString());
        lines.removeEmptyStrings();
        return lines;
    };
    const auto replies = exchange(endpoint,
        R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","clientInfo":{"name":"Test client"}}})" "\n"
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})" "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})" "\n"
        R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"create_tracks","arguments":{"type":"midi","name":"Celli"}}})" "\n");
    require(replies.size() == 3, "D89: a reply per request, none for the notification");
    require(json(replies[0])["result"]["serverInfo"]["name"].toString() == "clef", "D89: handshake");
    require(json(replies[1])["result"]["tools"].size() == static_cast<int>(ToolLayer::definitions().size()), "D89: tools/list");
    require(!static_cast<bool>(json(replies[2])["result"]["isError"]) && session.trackNames().contains("Celli") && seenClient == "Test client",
            "D89: tools/call acts on the session under the client's name");

    const auto wrong = directory.getChildFile("wrong.json");
    require(wrong.replaceWithText(endpoint.loadFileAsString().replace(json(endpoint.loadFileAsString())["token"].toString(), "wrong")), "D89: a wrong token");
    const auto refused = exchange(wrong, R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})" "\n");
    require(refused.size() == 1 && json(refused[0])["error"]["message"].toString().contains("token"), "D89: the wrong token is refused");

    server.stop();
    require(!endpoint.existsAsFile(), "D89: stopping removes the endpoint");
    const auto closed = exchange(endpoint, R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})" "\n");
    require(closed.size() == 1 && json(closed[0])["error"]["message"].toString().contains("not accepting"), "D89: a clear error with the app off");
}

inline void checkAssistantProviders(const juce::File& directory)
{
    using namespace assistantChecks;
    using namespace assistant;
    {
        auto adapter = makeAdapter({ "anthropic", "claude-opus-5-5", "https://api.anthropic.com" });
        adapter->addUser("Add a cello");
        auto request = adapter->request("sk-test");
        require(request.url == "https://api.anthropic.com/v1/messages" && request.headers.contains("x-api-key: sk-test")
                && json(request.body)["tools"][0]["input_schema"].isObject() && json(request.body)["fallbacks"].toString() == "default",
                "D89: the Anthropic request");
        require(json(request.body)["output_config"]["effort"].toString() == "medium", "D132: medium effort by default");
        adapter->setEffort("high");
        require(json(adapter->request("k").body)["output_config"]["effort"].toString() == "high", "D132: a new effort, same conversation");
        adapter->setEffort({});
        require(!json(adapter->request("k").body).hasProperty("output_config"), "D132: the provider default sends no effort");
        require(adapter->read(429, R"({"error":{"message":"Slow down."}})").error.contains("rate limited"), "D89: a provider error");
        const auto reply = adapter->read(200, R"({"stop_reason":"tool_use","content":[{"type":"thinking","thinking":"","signature":"s"},
            {"type":"text","text":"Adding."},{"type":"tool_use","id":"t1","name":"create_tracks","input":{"type":"midi"}}]})");
        require(reply.error.isEmpty() && reply.text == "Adding." && reply.calls.size() == 1 && reply.calls[0].arguments["type"].toString() == "midi",
                "D89: the Anthropic reply");
        adapter->addResults({ { "t1", "done", false } });
        const auto sent = json(adapter->request("k").body)["messages"];
        require(sent.size() == 3 && sent[1]["content"].size() == 3 && sent[2]["content"][0]["tool_use_id"].toString() == "t1",
                "D89: the assistant turn goes back as received, with its result");
    }
    {
        auto adapter = makeAdapter({ "openai", "local", "http://localhost:11434/v1/" });
        adapter->addUser("Add a cello");
        const auto request = adapter->request({});
        require(request.url == "http://localhost:11434/v1/chat/completions" && !request.headers.contains("authorization")
                && json(request.body)["tools"][0]["function"]["parameters"].isObject(), "D89: the OpenAI-compatible request");
        require(json(request.body)["reasoning_effort"].toString() == "medium", "D132: the OpenAI-compatible effort");
        const auto reply = adapter->read(200, R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","content":null,
            "tool_calls":[{"id":"c1","type":"function","function":{"name":"set_tempo","arguments":"{\"bpm\":80}"}}]}}]})");
        require(reply.calls.size() == 1 && static_cast<int>(reply.calls[0].arguments["bpm"]) == 80, "D89: the OpenAI-compatible reply");
        adapter->addResults({ { "c1", "done", false } });
        require(json(adapter->request({}).body)["messages"][3]["tool_call_id"].toString() == "c1", "D89: its tool result");
    }
    // ---- The agent loop --------------------------------------------------------------------------
    ProjectSession session(directory.getChildFile("AssistantLoop"));
    require(session.newComposition(false).wasOk(), "D89: an empty composition");
    ToolLayer tools(session, nullptr);
    Assistant chat(tools);
    std::atomic<int> round { 0 };
    chat.transport = [&](const HttpRequest&, juce::String& body)
    {
        switch (round++)
        {
            case 0: body = R"({"error":{"message":"Overloaded"}})"; return 529;
            case 1: body = R"({"stop_reason":"tool_use","content":[{"type":"tool_use","id":"t1","name":"set_tempo","input":{"bpm":64}}]})"; return 200;
            default: body = R"({"stop_reason":"end_turn","content":[{"type":"text","text":"Done."}]})"; return 200;
        }
    };
    chat.send("Slower");
    pumpUntil([&] { return !chat.busy(); }, "D89: the turn ends");
    require(chat.canRetry() && chat.transcript().back().kind == Entry::Kind::error, "D89: a provider error offers Retry");
    chat.retry();
    pumpUntil([&] { return !chat.busy(); }, "D89: the retried turn ends");
    require(std::abs(session.tempo() - 64) < 0.01 && chat.transcript().size() == 3 && chat.transcript()[1].undoName == "AI: set tempo"
            && chat.transcript()[2].text == "Done.", "D89: call, undo name and answer are listed");

    // Stop withdraws an open question and ends the turn between calls.
    ToolLayer::Answer pending;
    tools.confirm = [&](const ToolLayer::Question&, ToolLayer::Answer answer) { pending = std::move(answer); };
    chat.onStop = [&] { if (auto answer = std::exchange(pending, nullptr)) answer(false, {}); };
    require(session.addTrack().wasOk(), "D89: a track to delete");
    const auto id = session.trackIdentity(0)[tracktion::IDs::id].toString();
    chat.newConversation();
    chat.transport = [id](const HttpRequest&, juce::String& body)
    {
        body = R"({"stop_reason":"tool_use","content":[{"type":"tool_use","id":"a","name":"delete_tracks","input":{"tracks":[")" + id
               + R"("]}},{"type":"tool_use","id":"b","name":"set_tempo","input":{"bpm":100}}]})";
        return 200;
    };
    chat.send("Delete it");
    pumpUntil([&] { return pending != nullptr; }, "D89: the turn waits for the composer");
    chat.stop();
    pumpUntil([&] { return !chat.busy(); }, "D89: Stop ends the turn");
    require(session.trackNames().size() >= 1 && std::abs(session.tempo() - 64) < 0.01 && chat.transcript().back().kind == Entry::Kind::note,
            "D89: nothing ran after Stop");
}

// The real drawer and confirmation with a scripted turn, written as PNGs for the design comparison.
inline void renderAssistant(const juce::File& directory, const juce::File& output)
{
    using namespace assistantChecks;
    using namespace assistant;
    composer::style::LookAndFeel look;
    juce::LookAndFeel::setDefaultLookAndFeel(&look);
    {
        ProjectSession session(directory.getChildFile("AssistantRender"));
        require(session.newComposition(false).wasOk(), "D89: an empty composition");
        ToolLayer tools(session, nullptr);
        Assistant chat(tools);
        std::atomic<int> round { 0 };
        chat.transport = [&](const HttpRequest&, juce::String& body)
        {
            if (round++ == 0)
                body = R"({"stop_reason":"tool_use","content":[{"type":"text","text":"I'll create the tracks, then write the chords."},
                    {"type":"tool_use","id":"1","name":"get_project","input":{}},
                    {"type":"tool_use","id":"2","name":"create_tracks","input":{"type":"midi","name":"Violins","count":2}},
                    {"type":"tool_use","id":"3","name":"write_chords","input":{"chords":[{"start":"1.1","end":"2.1","chord":"Dm"}]}},
                    {"type":"tool_use","id":"4","name":"add_rack_plugin","input":{"rack":"none","plugin":"Valhalla Room"}}]})";
            else body = R"({"stop_reason":"end_turn","content":[{"type":"text","text":"The plugin isn't installed. Pick one of your reverbs?"}]})";
            return 200;
        };
        AssistantPanel panel(chat);
        chat.onChanged = [&] { panel.refresh(); };
        panel.setSize(AssistantPanel::width, 640);
        panel.setState(AssistantPanel::State::ready, "claude-opus-5-5", "Anthropic");
        chat.send("Create two violin tracks and write a D minor chord, then add a reverb.");
        pumpUntil([&] { return !chat.busy(); }, "D89: the rendered turn ends");
        chat.toggle(4);
        const auto save = [&](juce::Component& component, const juce::String& name)
        {
            const auto image = component.createComponentSnapshot(component.getLocalBounds(), true, 2.0f);
            const auto file = output.getChildFile(name);
            file.deleteFile();
            juce::FileOutputStream stream(file);
            require(stream.openedOk() && juce::PNGImageFormat().writeImageToStream(image, stream), "D89: write the snapshot");
        };
        save(panel, "assistant.png");
        panel.setState(AssistantPanel::State::off, "claude-opus-5-5", "Anthropic");
        chat.newConversation();
        save(panel, "assistant-off.png");
        ToolLayer::Question question;
        question.source = juce::String::fromUTF8("ASSISTANT \xc2\xb7 Anthropic \xc2\xb7 claude-opus-5-5");
        question.heading = "Render to files?";
        question.body = "It wants to render Elegy - Project - Mix.wav.";
        question.path = juce::File("/Users/composer/Music/Clef/Elegy/Renders");
        question.canChangeFolder = true;
        AssistantQuestion box(question, [](bool, juce::File) {});
        box.setSize(560, 320);
        save(box, "assistant-question.png");
    }
    juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
}

inline void checkAssistant(const juce::File& directory, const juce::File& bridge)
{
    require(directory.createDirectory().wasOk(), "D89: a working folder");
    checkAssistantTools(directory);
    checkAssistantCommands(directory);
    checkAssistantMcp(directory, bridge);
    checkAssistantProviders(directory);
}
}
