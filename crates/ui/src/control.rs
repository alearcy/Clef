//! Private, explicitly launched disposable-app control. Normal launches never bind a socket.
use crate::*;
use eframe::icon_data::IconDataExt;
use serde_json::{Value, json};
use std::collections::BTreeMap;
use std::io::{BufRead, Read, Write};
use std::os::unix::{fs::OpenOptionsExt, net::UnixListener};
use std::path::Path;
use std::sync::{
    Arc,
    atomic::{AtomicBool, Ordering},
};

struct Message {
    request: Value,
    reply: mpsc::SyncSender<Value>,
}

struct Pending {
    id: String,
    deadline: Instant,
    failure: Option<String>,
    command: Option<Command>,
    first_action: u64,
    last_action: u64,
}

struct Screenshot {
    id: String,
    deadline: Instant,
    next_attempt: Instant,
    tag: egui::UserData,
}

pub(crate) struct Server {
    receive: mpsc::Receiver<Message>,
    stop: Arc<AtomicBool>,
    thread: Option<std::thread::JoinHandle<()>>,
    pending: Option<Pending>,
    results: BTreeMap<String, Value>,
    revision: u64,
    screenshot: Option<Screenshot>,
    root: project::TemporaryDirectory,
}

impl Server {
    fn start(descriptor: &Path) -> Result<Self> {
        let root = project::TemporaryDirectory::new("t20-app")?;
        std::fs::create_dir(root.0.join("support"))?;
        std::fs::create_dir(root.0.join("projects"))?;
        std::fs::create_dir(root.0.join("screenshots"))?;
        let socket = root.0.join("control.sock");
        let listener = UnixListener::bind(&socket)?;
        listener.set_nonblocking(true)?;
        let mut random = [0u8; 32];
        std::fs::File::open("/dev/urandom")?.read_exact(&mut random)?;
        let capability: String = random.iter().map(|b| format!("{b:02x}")).collect();
        let mut file = std::fs::OpenOptions::new()
            .write(true)
            .create_new(true)
            .mode(0o600)
            .open(descriptor)?;
        file.write_all(
            json!({"version": 1, "pid": std::process::id(), "socket": socket,
            "capability": capability, "root": root.0})
            .to_string()
            .as_bytes(),
        )?;
        file.sync_all()?;
        let (send, receive) = mpsc::sync_channel(8);
        let stop = Arc::new(AtomicBool::new(false));
        let stopping = stop.clone();
        let thread = std::thread::spawn(move || {
            while !stopping.load(Ordering::Acquire) {
                let Ok((mut socket, _)) = listener.accept() else {
                    std::thread::sleep(Duration::from_millis(5));
                    continue;
                };
                let _ = socket.set_nonblocking(false);
                let _ = socket.set_read_timeout(Some(Duration::from_millis(200)));
                let _ = socket.set_write_timeout(Some(Duration::from_secs(2)));
                let mut request_id = None;
                let result = (|| -> Result<Value> {
                    let mut input = String::new();
                    std::io::BufReader::new(socket.try_clone()?)
                        .take(65537)
                        .read_line(&mut input)?;
                    if input.len() > 65536 {
                        return Err("request exceeds 65536 bytes".into());
                    }
                    let request: Value = serde_json::from_str(&input)?;
                    if request["capability"].as_str() != Some(capability.as_str()) {
                        return Err("invalid instance capability".into());
                    }
                    request_id = request["id"]
                        .as_str()
                        .filter(|id| id.len() <= 64)
                        .map(str::to_owned);
                    let (reply, result) = mpsc::sync_channel(1);
                    send.try_send(Message { request, reply })
                        .map_err(|_| "control queue unavailable")?;
                    let deadline = Instant::now() + Duration::from_secs(10);
                    loop {
                        match result.recv_timeout(Duration::from_millis(100)) {
                            Ok(value) => return Ok(value),
                            Err(mpsc::RecvTimeoutError::Disconnected) => {
                                return Err("app exited".into());
                            }
                            Err(mpsc::RecvTimeoutError::Timeout) => {}
                        }
                        if stopping.load(Ordering::Acquire) || Instant::now() >= deadline {
                            return Err("control response timed out".into());
                        }
                    }
                })()
                .unwrap_or_else(|error| {
                    let error = error.to_string();
                    let outcome = if error.contains("timed out") {
                        "timed_out"
                    } else if error == "app exited" {
                        "failed"
                    } else {
                        "rejected"
                    };
                    json!({"id":request_id,"outcome":outcome,"error":error})
                });
                if let Ok(mut response) = serde_json::to_vec(&result) {
                    response.push(b'\n');
                    if let Err(error) = socket.write_all(&response) {
                        eprintln!("Regression control reply failed: {error}");
                    }
                }
            }
        });
        Ok(Self {
            receive,
            stop,
            thread: Some(thread),
            pending: None,
            results: BTreeMap::new(),
            revision: 0,
            screenshot: None,
            root,
        })
    }

    fn record(&mut self, id: &str, outcome: &str, error: Option<String>) {
        self.results.insert(
            id.into(),
            json!({"id":id,"outcome":outcome,"error":error,"revision":self.revision}),
        );
        while self.results.len() > 64 {
            self.results.pop_first();
        }
    }

    fn project_path(&self, path: &str) -> Result<PathBuf> {
        let path = Path::new(path);
        let parent = path
            .parent()
            .ok_or("file needs a parent directory")?
            .canonicalize()?;
        let root = self.root.0.join("projects").canonicalize()?;
        if !parent.starts_with(&root) {
            return Err("file must be inside the disposable projects root".into());
        }
        if std::fs::symlink_metadata(path).is_ok_and(|m| m.file_type().is_symlink()) {
            return Err("symlink files are not accepted by regression control".into());
        }
        Ok(parent.join(path.file_name().ok_or("file name missing")?))
    }
}

impl Drop for Server {
    fn drop(&mut self) {
        self.stop.store(true, Ordering::Release);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

pub fn run_regression(executable: PathBuf, descriptor: &Path) -> Result<()> {
    let server = Server::start(descriptor)?;
    eframe::run_native(
        "Clef Regression",
        eframe::NativeOptions {
            viewport: egui::ViewportBuilder::default().with_inner_size([1024.0, 640.0]),
            ..Default::default()
        },
        Box::new(move |cc| {
            let mut app = App::with_support(
                cc.egui_ctx.clone(),
                executable,
                Some(&server.root.0.join("support")),
            );
            app.control = Some(server);
            Ok(Box::new(app))
        }),
    )
    .map_err(|e| e.to_string().into())
}

impl App {
    pub(crate) fn control_acknowledge(&mut self, success: bool) {
        if !success
            && let Some(pending) = self.control.as_mut().and_then(|s| s.pending.as_mut())
            && (pending.first_action..=pending.last_action).contains(&self.actions_completed)
        {
            pending.failure = Some(self.view.message.clone());
        }
    }

    fn control_state(&self, server: &Server) -> Value {
        json!({"revision":server.revision,"origin":server.pending.as_ref().map(|p| &p.id),
            "project":{"path":self.view.path,"dirty":self.view.dirty,"open":self.view.project_open},
            "selected":self.view.selected,"transport":{"tick":self.view.transport.tick,
                "phase":format!("{:?}",self.view.transport.phase),"pending":self.view.transport.pending},
            "history":{"cursor":self.view.edit_history.cursor,"length":self.view.edit_history.labels.len()},
            "tracks":self.view.project.tracks.iter().map(|t| json!({"id":t.id,"name":t.name,"output":t.output,
                "sends":t.sends,"loading":self.view.state(t.id).map(|s|s.loading),
                "ready":self.view.state(t.id).is_some_and(|s|s.status == "Ready"),
                "failure":self.view.state(t.id).map(|s|&s.load_error)})).collect::<Vec<_>>(),
            "modal":self.confirm.is_some(),
            "modal_kind":self.confirm.as_ref().map(|c|match c {
                Confirm::Unsaved(_) => "unsaved", Confirm::Overwrite(_) => "overwrite", Confirm::Remove(_) => "remove",
                Confirm::Replace(_) => "replace", Confirm::Restart => "restart", Confirm::Reactivate(_) => "reactivate",
                Confirm::Retained(_) => "retained-state", Confirm::SplitClips(_,_) => "split-notes",
            }),
            "file_picker":self.file.is_some(),
            "file_mode":self.file.as_ref().map(|f|match f.mode {
                FileMode::Open => "open", FileMode::Save => "save", FileMode::Import => "import",
                FileMode::Locate => "locate", FileMode::Relink(_) => "relink",
            }),"editor":self.view.editor,
            "inserts":self.view.inserts.iter().map(|(id,s)|json!({"id":id,"failure":s.error,
                "late":s.late,"missing":s.missing,"state_lost":s.loss_version.is_some(),"editor":s.editor})).collect::<Vec<_>>(),
            "commands":commands::SPECS.iter().map(|s|json!({"id":s.id,"title":s.title,"available":self.enabled(s.command)})).collect::<Vec<_>>(),
            "results":server.results,"message":self.view.message})
    }

    pub(crate) fn control_screenshot(&mut self, ctx: &egui::Context) {
        let now = Instant::now();
        if let Some(pending) = self.control.as_mut().and_then(|s| s.screenshot.as_mut())
            && now >= pending.next_attempt
            && now < pending.deadline
        {
            pending.next_attempt = now + Duration::from_secs(1);
            ctx.send_viewport_cmd_to(
                egui::ViewportId::ROOT,
                egui::ViewportCommand::Screenshot(pending.tag.clone()),
            );
        }
    }

    pub(crate) fn poll_control(&mut self, ctx: &egui::Context) {
        let Some(mut server) = self.control.take() else {
            return;
        };
        server.revision += 1;
        let screenshot = server.screenshot.as_ref().and_then(|pending| {
            ctx.input(|i| {
                i.events.iter().find_map(|e| match e {
                    egui::Event::Screenshot {
                        viewport_id,
                        user_data,
                        image,
                    } if *viewport_id == egui::ViewportId::ROOT && user_data == &pending.tag => {
                        Some(image.clone())
                    }
                    _ => None,
                })
            })
        });
        if let Some(image) = screenshot
            && let Some(Screenshot { id, .. }) = server.screenshot.take()
        {
            let result = (|| -> Result<PathBuf> {
                let icon = egui::IconData {
                    rgba: image
                        .pixels
                        .iter()
                        .flat_map(|p| p.to_srgba_unmultiplied())
                        .collect(),
                    width: image.size[0] as u32,
                    height: image.size[1] as u32,
                };
                let path = server.root.0.join("screenshots").join(format!("{id}.png"));
                let mut file = std::fs::OpenOptions::new()
                    .write(true)
                    .create_new(true)
                    .open(&path)?;
                file.write_all(&icon.to_png_bytes()?)?;
                Ok(path)
            })();
            match result {
                Ok(path) => {
                    server.record(&id, "completed", None);
                    server.results.get_mut(&id).unwrap()["screenshot"] = json!(path);
                }
                Err(e) => server.record(&id, "failed", Some(e.to_string())),
            }
        }
        if server
            .screenshot
            .as_ref()
            .is_some_and(|pending| Instant::now() >= pending.deadline)
            && let Some(Screenshot { id, .. }) = server.screenshot.take()
        {
            server.record(&id, "timed_out", Some("screenshot not delivered".into()));
        }
        if let Some(pending) = server.pending.take() {
            if let Some(error) = pending.failure {
                server.record(&pending.id, "failed", Some(error));
            } else if Instant::now() >= pending.deadline {
                server.record(&pending.id, "timed_out", None);
            } else if self.actions_in_flight == 0
                && self.confirm.is_none()
                && self.file.is_none()
                && !self.view.transport.pending
                && !self.view.tracks.iter().any(|t| t.loading)
                && match pending.command {
                    Some(Command::Editor) => self.view.editor,
                    Some(Command::CloseEditor) => !self.view.editor,
                    Some(Command::Play) => {
                        self.view.transport.phase == clef_session::TransportPhase::Playing
                    }
                    Some(Command::Stop) => {
                        self.view.transport.phase == clef_session::TransportPhase::Stopped
                    }
                    _ => true,
                }
            {
                server.record(&pending.id, "completed", None);
            } else {
                server.pending = Some(pending);
            }
        }
        for _ in 0..8 {
            let Ok(message) = server.receive.try_recv() else {
                break;
            };
            let id = message.request["id"].as_str().unwrap_or("");
            let operation = message.request["operation"].as_str().unwrap_or("");
            let result = if operation == "state" {
                Ok("completed")
            } else if id.is_empty()
                || id.len() > 64
                || !id
                    .bytes()
                    .all(|b| b.is_ascii_alphanumeric() || b == b'-' || b == b'_')
            {
                Err("id must contain 1..=64 ASCII letters, digits, '-' or '_'".into())
            } else if server.results.contains_key(id) {
                Err("request id already used".into())
            } else {
                self.control_operation(&mut server, id, operation, &message.request, ctx)
            };
            let mut error = None;
            let outcome = match result {
                Ok(outcome) => {
                    if operation != "state" {
                        server.record(id, outcome, None);
                    }
                    outcome
                }
                Err(reason) => {
                    if !server.results.contains_key(id) {
                        server.record(id, "rejected", Some(reason.clone()));
                    }
                    error = Some(reason);
                    "rejected"
                }
            };
            let _ = message
                .reply
                .send(json!({"id":id,"outcome":outcome,"error":error,"state":self.control_state(&server)}));
        }
        ctx.request_repaint_after(Duration::from_millis(10));
        self.control = Some(server);
    }

    fn control_operation(
        &mut self,
        server: &mut Server,
        id: &str,
        operation: &str,
        request: &Value,
        ctx: &egui::Context,
    ) -> std::result::Result<&'static str, String> {
        match operation {
            "invoke" => {
                if server.pending.is_some() {
                    return Err("another command is pending".into());
                }
                let spec = commands::SPECS
                    .iter()
                    .find(|s| Some(s.id) == request["command"].as_str())
                    .ok_or("unknown command")?;
                if !self.enabled(spec.command) {
                    return Err("command is disabled".into());
                }
                let first_action = self.actions_submitted + 1;
                self.dispatch(spec.command, ctx);
                if let Some(picker) = &mut self.file {
                    picker.folder = server.root.0.join("projects");
                    picker.listing = None;
                }
                server.pending = Some(Pending {
                    id: id.into(),
                    deadline: Instant::now() + Duration::from_secs(30),
                    failure: None,
                    command: Some(spec.command),
                    first_action,
                    last_action: self.actions_submitted,
                });
                Ok("accepted")
            }
            "select" => {
                if server.pending.is_some()
                    || self.busy_since.is_some()
                    || self.confirm.is_some()
                    || self.file.is_some()
                {
                    return Err("selection unavailable".into());
                }
                let track = request["track"].as_u64().ok_or("track id missing")?;
                if !self.view.project.tracks.iter().any(|t| t.id == track) {
                    return Err("unknown track".into());
                }
                self.select_single_track(track);
                server.pending = Some(Pending {
                    id: id.into(),
                    deadline: Instant::now() + Duration::from_secs(30),
                    failure: None,
                    command: None,
                    first_action: self.actions_submitted,
                    last_action: self.actions_submitted,
                });
                Ok("accepted")
            }
            "file" => {
                let mode = self.file.as_ref().ok_or("no file picker")?.mode;
                if request["cancel"].as_bool() == Some(true) {
                    self.cancel_file();
                    if let Some(p) = server.pending.take() {
                        server.record(&p.id, "cancelled", None);
                    }
                } else {
                    let path = server
                        .project_path(request["path"].as_str().ok_or("file path missing")?)
                        .map_err(|e| e.to_string())?;
                    self.choose_file(mode, path, ctx);
                    if let Some(p) = &mut server.pending {
                        p.last_action = self.actions_submitted;
                    }
                }
                Ok("completed")
            }
            "confirm" => {
                if self.confirm.is_none() {
                    return Err("no confirmation dialog".into());
                }
                let choice = request["choice"]
                    .as_u64()
                    .filter(|c| *c <= 2)
                    .ok_or("choice must be 0, 1 or 2")? as usize;
                if choice == 1 && !matches!(self.confirm, Some(Confirm::Unsaved(_))) {
                    return Err(
                        "Discard is available only for an unsaved-project confirmation".into(),
                    );
                }
                self.resolve_confirmation(choice, ctx);
                if let Some(p) = &mut server.pending {
                    p.last_action = self.actions_submitted;
                }
                if choice == 2
                    && let Some(p) = server.pending.take()
                {
                    server.record(&p.id, "cancelled", None);
                }
                Ok("completed")
            }
            "screenshot" => {
                if server.screenshot.is_some() {
                    return Err("screenshot pending".into());
                }
                let now = Instant::now();
                server.screenshot = Some(Screenshot {
                    id: id.into(),
                    deadline: now + Duration::from_secs(30),
                    next_attempt: now,
                    tag: egui::UserData::new(()),
                });
                ctx.send_viewport_cmd_to(egui::ViewportId::ROOT, egui::ViewportCommand::Focus);
                ctx.request_repaint();
                Ok("accepted")
            }
            _ => Err("unknown operation".into()),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn detached() -> (Server, mpsc::SyncSender<Message>) {
        let root = project::TemporaryDirectory::new("t20-control-test").unwrap();
        std::fs::create_dir(root.0.join("projects")).unwrap();
        let (send, receive) = mpsc::sync_channel(8);
        (
            Server {
                receive,
                stop: Arc::new(AtomicBool::new(false)),
                thread: None,
                pending: None,
                results: BTreeMap::new(),
                revision: 0,
                screenshot: None,
                root,
            },
            send,
        )
    }

    #[test]
    fn disabled_unknown_and_duplicate_requests_never_complete_as_executed() {
        let ctx = egui::Context::default();
        let mut app = App::new(ctx.clone(), PathBuf::from("unused-without-plugins"));
        let (server, send) = detached();
        app.control = Some(server);
        for (id, command) in [
            ("disabled", "edit.undo"),
            ("unknown", "nonexistent"),
            ("disabled", "file.new"),
        ] {
            let (reply, result) = mpsc::sync_channel(1);
            send.send(Message {
                request: json!({"id":id,"operation":"invoke","command":command}),
                reply,
            })
            .unwrap();
            app.poll_control(&ctx);
            let response = result.try_recv().unwrap();
            assert_eq!(response["outcome"], "rejected");
            assert!(!app.view.project_open);
            assert_eq!(app.actions_in_flight, 0);
        }
        assert_eq!(
            app.control.as_ref().unwrap().results["disabled"]["outcome"],
            "rejected"
        );
    }

    #[test]
    fn file_scope_rejects_parent_escape_and_symlink_targets() {
        let (server, _) = detached();
        let inside = server.root.0.join("projects/Untitled.clef");
        assert_eq!(
            server.project_path(inside.to_str().unwrap()).unwrap(),
            inside
                .parent()
                .unwrap()
                .canonicalize()
                .unwrap()
                .join("Untitled.clef")
        );
        assert!(
            server
                .project_path(server.root.0.join("Outside.clef").to_str().unwrap())
                .is_err()
        );
        let link = server.root.0.join("projects/link.clef");
        std::os::unix::fs::symlink(server.root.0.join("Outside.clef"), &link).unwrap();
        assert!(server.project_path(link.to_str().unwrap()).is_err());
    }

    #[test]
    fn command_failure_is_correlated_only_to_its_action_tickets() {
        let ctx = egui::Context::default();
        let mut app = App::new(ctx, PathBuf::from("unused-without-plugins"));
        let (mut server, _) = detached();
        server.pending = Some(Pending {
            id: "current".into(),
            deadline: Instant::now() + Duration::from_secs(1),
            failure: None,
            command: None,
            first_action: 3,
            last_action: 3,
        });
        app.control = Some(server);
        app.actions_completed = 2;
        app.control_acknowledge(false);
        assert!(
            app.control
                .as_ref()
                .unwrap()
                .pending
                .as_ref()
                .unwrap()
                .failure
                .is_none()
        );
        app.actions_completed = 3;
        app.view.message = "save failed".into();
        app.control_acknowledge(false);
        assert_eq!(
            app.control
                .as_ref()
                .unwrap()
                .pending
                .as_ref()
                .unwrap()
                .failure
                .as_deref(),
            Some("save failed")
        );
    }

    #[test]
    fn screenshot_retries_and_accepts_only_its_root_viewport_reply() {
        let ctx = egui::Context::default();
        let mut app = App::new(ctx.clone(), PathBuf::from("unused-without-plugins"));
        let (server, send) = detached();
        std::fs::create_dir(server.root.0.join("screenshots")).unwrap();
        app.control = Some(server);
        let (reply, result) = mpsc::sync_channel(1);
        send.send(Message {
            request: json!({"id":"capture","operation":"screenshot"}),
            reply,
        })
        .unwrap();
        app.poll_control(&ctx);
        assert_eq!(result.try_recv().unwrap()["outcome"], "accepted");

        for _ in 0..2 {
            let pending = app.control.as_mut().unwrap().screenshot.as_mut().unwrap();
            pending.next_attempt = Instant::now();
            let expected = pending.tag.clone();
            let frame = ctx.run_ui(Default::default(), |ui| app.control_screenshot(ui.ctx()));
            assert!(frame.viewport_output[&egui::ViewportId::ROOT].commands.iter().any(|command|
                matches!(command, egui::ViewportCommand::Screenshot(tag) if tag == &expected)));
        }

        let matching = app
            .control
            .as_ref()
            .unwrap()
            .screenshot
            .as_ref()
            .unwrap()
            .tag
            .clone();
        for (viewport_id, user_data, outcome) in [
            (egui::ViewportId::ROOT, egui::UserData::new(()), "accepted"),
            (
                egui::ViewportId::from_hash_of("other"),
                matching.clone(),
                "accepted",
            ),
            (egui::ViewportId::ROOT, matching, "completed"),
        ] {
            let raw = egui::RawInput {
                events: vec![egui::Event::Screenshot {
                    viewport_id,
                    user_data,
                    image: Arc::new(egui::ColorImage::filled([1, 1], egui::Color32::BLUE)),
                }],
                ..Default::default()
            };
            let _ = ctx.run_ui(raw, |ui| app.poll_control(ui.ctx()));
            assert_eq!(
                app.control.as_ref().unwrap().results["capture"]["outcome"],
                outcome
            );
        }
    }
}
