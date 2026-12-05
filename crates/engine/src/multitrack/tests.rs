use super::*;
#[test]
fn midi_time_uses_the_device_anchor_instead_of_stream_startup_wall_time() {
    let clock = Clock::new();
    assert_eq!(clock.event_position(1_000_000_000, 48000), None);
    clock.anchor_sequence.store(2, Ordering::Release);
    clock.anchor_frame.store(1000, Ordering::Relaxed);
    clock.anchor_ns.store(5_000_000_000, Ordering::Relaxed);
    assert_eq!(clock.event_position(5_002_000_000, 48000), Some((1096, 0)));
    clock.anchor_sequence.store(3, Ordering::Release);
    clock.played.store(1280, Ordering::Release);
    assert_eq!(clock.event_position(5_002_000_000, 48000), Some((1280, 0)));
}
/// T53: a router over three active slots (tracks 10, 20, 30), with each slot's queue and the
/// capture ring.
fn router() -> (
    Arc<Clock>,
    midi_input::MidiRouter,
    Vec<rtrb::Consumer<Input>>,
    rtrb::Consumer<Captured>,
) {
    let clock = Arc::new(Clock::new());
    let mut senders = Vec::new();
    let mut queues = Vec::new();
    for (slot, stats) in clock.tracks.iter().enumerate() {
        if slot < 3 {
            stats.id.store(10 * (slot as u64 + 1), Ordering::Relaxed);
            stats.active.store(true, Ordering::Relaxed);
        }
        let (tx, rx) = RingBuffer::new(16);
        senders.push(tx);
        queues.push(rx);
    }
    let (capture_tx, capture) = RingBuffer::new(64);
    let router = midi_input::MidiRouter::new(clock.clone(), senders, capture_tx);
    (clock, router, queues, capture)
}
fn received(queues: &mut [rtrb::Consumer<Input>]) -> Vec<(usize, [u8; 3])> {
    let mut all = Vec::new();
    for (slot, queue) in queues.iter_mut().enumerate() {
        while let Ok(input) = queue.pop() {
            all.push((slot, input.bytes));
        }
    }
    all
}
fn listener(id: u64, input: InputFilter, channel: Option<u8>) -> Listener {
    Listener {
        id,
        route: LiveRoute { input, channel },
    }
}
#[test]
fn t53_live_midi_reaches_every_listening_track_whose_route_accepts_it() {
    let (clock, mut router, mut queues, _) = router();
    clock.set_listeners(&[
        listener(10, InputFilter::Input(0), None),
        listener(20, InputFilter::Input(1), Some(9)),
        listener(30, InputFilter::All, None),
    ]);
    let at = |_: &Clock| Some((100, 0));
    router.route(0, &[0x90, 60, 100], at);
    assert_eq!(
        received(&mut queues),
        [(0, [0x90, 60, 100]), (2, [0x90, 60, 100])]
    );
    router.route(1, &[0x99, 36, 90], at);
    assert_eq!(
        received(&mut queues),
        [(1, [0x99, 36, 90]), (2, [0x99, 36, 90])]
    );
    router.route(1, &[0x90, 62, 90], at);
    assert_eq!(received(&mut queues), [(2, [0x90, 62, 90])]);
    // An unavailable route receives nothing; with no listener nothing is delivered.
    clock.set_listeners(&[listener(10, InputFilter::Unavailable, None)]);
    router.route(0, &[0x90, 64, 100], at);
    router.route(0, &[0xb0, 1, 10], at);
    assert_eq!(received(&mut queues), []);
    clock.select(0);
    router.route(0, &[0x90, 65, 100], at);
    assert_eq!(received(&mut queues), []);
}
#[test]
fn t53_note_offs_follow_their_note_ons_across_route_and_arm_changes() {
    let (clock, mut router, mut queues, _) = router();
    let at = |_: &Clock| Some((100, 0));
    clock.set_listeners(&[
        listener(10, InputFilter::All, None),
        listener(20, InputFilter::All, None),
    ]);
    router.route(0, &[0x90, 60, 100], at);
    received(&mut queues);
    // Track 10 stops listening (it is asked to release) and track 30 starts.
    clock.set_listeners(&[
        listener(20, InputFilter::All, None),
        listener(30, InputFilter::All, None),
    ]);
    assert!(clock.tracks[0].release.load(Ordering::Acquire));
    assert!(!clock.tracks[1].release.load(Ordering::Acquire));
    router.route(0, &[0x80, 60, 0], at);
    assert_eq!(
        received(&mut queues),
        [(0, [0x80, 60, 0]), (1, [0x80, 60, 0])]
    );
    // An orphan release, or one from another input or channel, reaches nobody.
    router.route(0, &[0x80, 60, 0], at);
    router.route(0, &[0x90, 61, 100], at);
    router.route(1, &[0x80, 61, 0], at);
    router.route(0, &[0x81, 61, 0], at);
    assert_eq!(
        received(&mut queues),
        [(1, [0x90, 61, 100]), (2, [0x90, 61, 100])]
    );
    // Note On with velocity 0 is a release.
    router.route(0, &[0x90, 61, 0], at);
    assert_eq!(
        received(&mut queues),
        [(1, [0x90, 61, 0]), (2, [0x90, 61, 0])]
    );
}
#[test]
fn t53_a_capture_records_each_capturing_track_and_its_controller_baseline() {
    let (clock, mut router, _queues, mut capture) = router();
    clock.set_listeners(&[
        listener(10, InputFilter::Input(0), None),
        listener(20, InputFilter::Input(1), Some(0)),
        listener(30, InputFilter::All, None),
    ]);
    let at = |_: &Clock| Some((100, 10));
    router.route(1, &[0xb0, 64, 127], at);
    router.route(0, &[0xb1, 1, 30], at);
    let baseline = clock.controls.baseline(LiveRoute {
        input: InputFilter::Input(1),
        channel: Some(0),
    });
    assert_eq!(baseline[0], [0xb0, 64, 127]);
    assert_eq!(baseline[4], [0; 3], "channel 2 is not on the route");
    let any = clock.controls.baseline(LiveRoute::ALL);
    assert_eq!((any[0], any[4]), ([0xb0, 64, 127], [0xb1, 1, 30]));
    assert_eq!(
        clock.controls.baseline(LiveRoute {
            input: InputFilter::Input(0),
            channel: None
        })[0],
        [0; 3]
    );
    clock.capturing.set(&[10, 20]);
    clock.capture_epoch.fetch_add(1, Ordering::SeqCst);
    router.route(0, &[0x90, 60, 100], at);
    router.route(1, &[0x90, 36, 100], at);
    let mut captured = Vec::new();
    while let Ok(event) = capture.pop() {
        captured.push((event.track, event.at, event.bytes));
    }
    assert_eq!(
        captured,
        [(10, 90, [0x90, 60, 100]), (20, 90, [0x90, 36, 100])],
        "track 30 listens but does not record"
    );
}
#[test]
fn buffered_source_blocks_are_not_skipped_at_driver_callback_boundaries() {
    assert_eq!(catch_up(1152, 1280, 1024), 1152);
    assert_eq!(catch_up(0, 1024, 1024), 0);
    assert_eq!(catch_up(128, 4096, 1024), 3072);
    assert_eq!(catch_up(128, 4097, 1024), 3200);
}
#[test]
fn independent_paths_sum_align_and_failed_path_cannot_replay_queued_audio() {
    let clock = Arc::new(Clock::new());
    let mut readers = Vec::new();
    for stats in clock.tracks[..3].iter().cloned() {
        let (mut tx, rx) = RingBuffer::new(4);
        stats.active.store(true, Ordering::Relaxed);
        stats.token.store(1, Ordering::Relaxed);
        let mut frames = [[0.0; 2]; BLOCK];
        frames[37] = [0.2; 2];
        // Different plugin latencies produce the same compensated arrival.
        tx.push(Packet {
            at: 257,
            epoch: 0,
            token: 1,
            transport: 0,
            frames,
        })
        .ok()
        .unwrap();
        readers.push(Reader {
            mix: ChannelMix::default(),
            used: false,
            epoch: 0,
            token: 0,
            transitioning: true,
            queue: rx,
            next: None,
            stats,
        });
    }
    let mut mix = Mix {
        mixer: DeviceMix::default(),
        routing: None,
        live: None,
        bus_frame: [[0.0; 2]; MAX_TRACKS],
        bus_ramps: std::array::from_fn(|_| (0, Ramp::default())),
        bus_peaks: [[0.0; 2]; MAX_TRACKS],
        order: SumOrder::new(MAX_TRACKS),
        readers,
        clock: clock.clone(),
        position: 0,
        channels: 2,
        pair: [0, 1],
        bound: 4,
        lead: 0,
        transport: None,
    };
    let mut out = vec![0.0; 800];
    mix.fill(&mut out, 0);
    assert!((out[(257 + 37) * 2] - 0.6).abs() < 1e-6);
    assert!(
        out.iter()
            .enumerate()
            .all(|(i, v)| i / 2 == 294 || *v == 0.0)
    );
    clock.tracks[0].failed.store(true, Ordering::Relaxed);
    let mut out = vec![1.0; BLOCK * 2];
    mix.fill(&mut out, 0);
    assert!(out.iter().all(|v| *v == 0.0));
}
/// A mix whose slots hold the given `(track id, sample)` pairs, each sample played at frame 0.
fn mix_of_slots(tracks: &[(u64, f32)]) -> Mix {
    let clock = Arc::new(Clock::new());
    let mut readers = Vec::new();
    for (stats, &(id, sample)) in clock.tracks.iter().cloned().zip(tracks) {
        let (mut tx, rx) = RingBuffer::new(4);
        stats.active.store(true, Ordering::Relaxed);
        stats.token.store(1, Ordering::Relaxed);
        stats.id.store(id, Ordering::Relaxed);
        let mut frames = [[0.0; 2]; BLOCK];
        frames[0] = [sample; 2];
        tx.push(Packet {
            at: 0,
            epoch: 0,
            token: 1,
            transport: 0,
            frames,
        })
        .ok()
        .unwrap();
        readers.push(Reader {
            mix: ChannelMix::default(),
            used: false,
            epoch: 0,
            token: 0,
            transitioning: true,
            queue: rx,
            next: None,
            stats,
        });
    }
    Mix {
        mixer: DeviceMix::default(),
        routing: None,
        live: None,
        bus_frame: [[0.0; 2]; MAX_TRACKS],
        bus_ramps: std::array::from_fn(|_| (0, Ramp::default())),
        bus_peaks: [[0.0; 2]; MAX_TRACKS],
        order: SumOrder::new(MAX_TRACKS),
        readers,
        clock,
        position: 0,
        channels: 2,
        pair: [0, 1],
        bound: 4,
        lead: 0,
        transport: None,
    }
}
#[test]
fn tracks_are_summed_in_track_order_whatever_slots_they_claimed() {
    // 0.5 + 2^-25 rounds back to 0.5, while 2^-25 + 2^-25 + 0.5 does not: float sums depend on
    // their order. The same tracks in other slots (another engine history) must sum alike.
    let tiny = 2.0_f32.powi(-25);
    let render = |tracks: &[(u64, f32)]| {
        let mut mix = mix_of_slots(tracks);
        let mut out = vec![0.0; BLOCK * 2];
        mix.fill(&mut out, 0);
        out[0]
    };
    let claimed_in_order = render(&[(1, 0.5), (2, tiny), (3, tiny)]);
    let claimed_reversed = render(&[(3, tiny), (2, tiny), (1, 0.5)]);
    assert_eq!(claimed_in_order.to_bits(), claimed_reversed.to_bits());
    assert_eq!(claimed_in_order, 0.5, "summed by track id: 0.5 first");
}
#[test]
fn callback_discards_old_generations_and_clips_only_the_final_sum() {
    let clock = Arc::new(Clock::new());
    let (mut tx, rx) = RingBuffer::new(4);
    let stats = clock.tracks[0].clone();
    stats.active.store(true, Ordering::Relaxed);
    tx.push(Packet {
        at: 0,
        epoch: 0,
        token: 0,
        transport: 0,
        frames: [[2.0; 2]; BLOCK],
    })
    .ok()
    .unwrap();
    let mut mix = Mix {
        mixer: DeviceMix::default(),
        routing: None,
        live: None,
        bus_frame: [[0.0; 2]; MAX_TRACKS],
        bus_ramps: std::array::from_fn(|_| (0, Ramp::default())),
        bus_peaks: [[0.0; 2]; MAX_TRACKS],
        order: SumOrder::new(MAX_TRACKS),
        readers: vec![Reader {
            mix: ChannelMix::default(),
            used: false,
            epoch: 0,
            token: 0,
            transitioning: true,
            queue: rx,
            next: None,
            stats,
        }],
        clock: clock.clone(),
        position: 0,
        channels: 2,
        pair: [0, 1],
        bound: 4,
        lead: 0,
        transport: None,
    };
    let mut out = [0.0; 2];
    mix.fill(&mut out, 0);
    assert_eq!(out, [1.0; 2]);
    assert_eq!(clock.clipped.load(Ordering::Relaxed), 2);
    assert_eq!(clock.tracks[0].take_meter(), [2.0; 2]);
    assert_eq!(clock.take_master_meter(), [2.0; 2]);
    assert_eq!(clock.take_master_meter(), [0.0; 2]);
    clock.epoch.store(1, Ordering::Release);
    mix.fill(&mut out, 0);
    assert_eq!(out, [0.0; 2]);
}
#[test]
fn alignment_waits_for_every_active_track_to_deliver_the_current_epoch() {
    let clock = Arc::new(Clock::new());
    let (mut tx, rx) = RingBuffer::new(4);
    let stats = clock.tracks[0].clone();
    stats.active.store(true, Ordering::Relaxed);
    let mut mix = Mix {
        mixer: DeviceMix::default(),
        routing: None,
        live: None,
        bus_frame: [[0.0; 2]; MAX_TRACKS],
        bus_ramps: std::array::from_fn(|_| (0, Ramp::default())),
        bus_peaks: [[0.0; 2]; MAX_TRACKS],
        order: SumOrder::new(MAX_TRACKS),
        readers: vec![Reader {
            mix: ChannelMix::default(),
            used: false,
            epoch: 0,
            token: 0,
            transitioning: true,
            queue: rx,
            next: None,
            stats,
        }],
        clock: clock.clone(),
        position: 0,
        channels: 2,
        pair: [0, 1],
        bound: 4,
        lead: 0,
        transport: None,
    };
    let mut out = [0.0; 2 * BLOCK];
    mix.fill(&mut out, 0);
    assert!(
        !clock.aligned(),
        "a joined track without packets is not aligned"
    );
    let packet = |at| Packet {
        at,
        epoch: 0,
        token: 0,
        transport: 0,
        frames: [[0.0; 2]; BLOCK],
    };
    tx.push(packet(BLOCK as u64)).ok().unwrap();
    mix.fill(&mut out, 0);
    assert!(clock.aligned(), "every active track delivered the epoch");
    clock.alignment_change.fetch_add(1, Ordering::AcqRel);
    assert!(!clock.aligned(), "a newly joined track clears alignment");
    tx.push(packet(2 * BLOCK as u64)).ok().unwrap();
    mix.fill(&mut out, 0);
    assert!(clock.aligned());
    clock.epoch.store(2, Ordering::Release);
    assert!(!clock.aligned(), "an epoch change clears alignment");
}
