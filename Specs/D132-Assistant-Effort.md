# D132 — Assistant reasoning effort

Status: approved by Arcy (2026-12-17), implemented and verified on Mac (2026-12-20).

## Goal

The Assistant's provider settings choose the model and also how hard it reasons. Both stay under the user's
control. Signing in with a ChatGPT subscription is out of scope: it needs a partner registration with OpenAI.

## Behaviour

- Settings › Assistant has an **Effort** row under Model: Provider default, Low, Medium, High. Medium is the
  default.
- The setting is kept per provider (`ai.effort.anthropic`, `ai.effort.openai` in the application settings).
- The drawer's model button shows the active effort alongside the provider and model (e.g. `Model: Anthropic · claude-opus-5-5 · Medium ▾`, or `Default` for Provider default).
- The drawer's model menu has an **Effort** submenu with the same four choices and a tick on the current one.
- Each choice is a registry command (`Assistant effort: …`), searchable and bindable, unavailable while a turn
  runs. The AI tool layer does not expose them.
- A new effort applies from the next request and keeps the conversation. A new provider, model or endpoint
  still starts a new conversation (D89).
- Anthropic: the request sends `output_config: { effort }`. OpenAI-compatible: it sends `reasoning_effort`.
- Provider default sends nothing, for servers or models that reject the field.

## Acceptance

- `checkAssistantProviders`: medium by default in both adapters, a changed effort in the next request of the same
  conversation, nothing sent for Provider default.
- On the Mac: the Settings row and the menu submenu change the effort, and a turn at each level succeeds with
  Anthropic.
