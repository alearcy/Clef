use super::*;

fn latency_plugin() -> Plugin {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../..");
    Plugin {
        path: root
            .join("validation-output/fixtures/ClefLatencyVST3.vst3")
            .canonicalize()
            .unwrap(),
        id: "5445535453594E5453494E4700000001".into(),
        name: "Clef Latency".into(),
        format: "VST3".into(),
    }
}

#[test]
#[ignore = "requires built Clef, bundled latency fixtures, macOS WindowServer and Unix sockets"]
fn saving_a_project_with_a_loaded_instrument_leaves_it_clean() {
    let executable = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../target/debug/clef");
    let mut harness = Harness::new(executable).unwrap();
    harness.apply(Action::New).unwrap();
    harness
        .apply(Action::AddTracks {
            kind: TrackKind::Instrument,
            count: 1,
            name: String::new(),
            plugin: Some(latency_plugin()),
        })
        .unwrap();
    harness
        .wait(Duration::from_secs(30), |view| {
            view.loaded && view.tracks.iter().all(|track| !track.loading)
        })
        .unwrap();
    assert!(harness.snapshot().dirty, "a new track is an unsaved change");
    // Running audio attaches the loaded instrument to the engine, as in the app.
    harness.start(48000).unwrap();

    let path = harness.root().join("Loaded.clef");
    harness
        .apply(Action::Save {
            path,
            replace: false,
            track_name: None,
            use_retained: vec![],
        })
        .unwrap();
    assert!(!harness.snapshot().dirty, "dirty immediately after Save");
    // Save restarts audio and re-attaches the instrument; that is not a user change.
    let settled = harness.wait(Duration::from_secs(3), |view| view.dirty);
    assert!(
        settled.is_err(),
        "dirty again after Save: {}",
        harness.snapshot().message
    );
}
