use super::*;

pub struct Backend {
    pub silence: Arc<AtomicBool>,
    pub send: mpsc::Sender<Action>,
    pub receive: mpsc::Receiver<(Snapshot, Option<bool>)>,
    thread: Option<std::thread::JoinHandle<()>>,
}
impl Backend {
    /// The application backend: history, preferences and quarantine in Clef's Application
    /// Support directory.
    pub fn spawn(executable: PathBuf, notify: impl Fn() + Send + 'static) -> Self {
        Self::start(move || Session::new(executable), notify, false)
    }

    /// A backend whose history, preferences and quarantine live in `support` instead of the
    /// user's Application Support directory, so tests never touch the user's recent projects.
    pub fn spawn_in(
        support: &Path,
        executable: PathBuf,
        notify: impl Fn() + Send + 'static,
    ) -> Self {
        let registry = support.join("quarantine.json");
        Self::start(
            move || Session::with_registry(registry, executable),
            notify,
            false,
        )
    }

    /// Explicit disposable-app driver; never chooses a physical audio or MIDI device.
    pub fn spawn_regression(
        support: &Path,
        executable: PathBuf,
        notify: impl Fn() + Send + 'static,
    ) -> Self {
        let registry = support.join("quarantine.json");
        Self::start(
            move || Session::with_registry(registry, executable),
            notify,
            true,
        )
    }

    fn start(
        session: impl FnOnce() -> Session + Send + 'static,
        notify: impl Fn() + Send + 'static,
        regression: bool,
    ) -> Self {
        let (send, actions) = mpsc::channel();
        let (updates, receive) = mpsc::channel();
        let silence = Arc::new(AtomicBool::new(true));
        let stopping = silence.clone();
        let thread = std::thread::spawn(move || {
            let mut session = session();
            if regression {
                session.regression_rate = Some(48000);
            }
            session.silence = stopping;
            session.load_history();
            let mut last_view = None;
            loop {
                let mut success = None;
                match actions.recv_timeout(Duration::from_millis(30)) {
                    Ok(Action::Shutdown) => break,
                    Ok(action) => {
                        let acknowledge = !matches!(
                            action,
                            Action::PreviewMix(_)
                                | Action::Send {
                                    edit: SendEdit::PreviewLevel { .. } | SendEdit::CancelPreview,
                                    ..
                                }
                        );
                        let result = session.apply(action);
                        if let Err(ref error) = result {
                            session.view.message = error.to_string();
                        }
                        success = acknowledge.then(|| result.is_ok());
                    }
                    Err(mpsc::RecvTimeoutError::Disconnected) => break,
                    Err(mpsc::RecvTimeoutError::Timeout) => {}
                }
                if regression && session.view.project_open {
                    if session.engine.is_none() && session.audio_pending {
                        session.audio_pending = false;
                        if let Err(error) = session.regression_start(48000) {
                            session.view.message = error.to_string();
                            success = success.map(|_| false);
                        }
                    }
                    if session.engine.is_some()
                        && let Err(error) = session.regression_advance(128)
                    {
                        session.view.message = error.to_string();
                        let _ = session.stop();
                    }
                }
                session.poll();
                session.poll_autosave(Instant::now());
                let view = session.view.for_ui();
                if success.is_none() && last_view.as_ref() == Some(&view) {
                    continue;
                }
                if updates.send((view.clone(), success)).is_err() {
                    break;
                }
                last_view = Some(view);
                notify();
            }
        });
        Self {
            silence,
            send,
            receive,
            thread: Some(thread),
        }
    }
}
impl Drop for Backend {
    fn drop(&mut self) {
        let _ = self.send.send(Action::Shutdown);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}
