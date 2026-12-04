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
#[test]
fn held_note_releases_cannot_migrate_to_a_new_selection_or_channel() {
    let mut owners = [u64::MAX; 16 * 128];
    assert!(belongs_to_selection(&mut owners, [0x90, 60, 80], 1));
    assert!(!belongs_to_selection(&mut owners, [0x80, 60, 0], 2));
    assert!(belongs_to_selection(&mut owners, [0x90, 60, 80], 2));
    assert!(!belongs_to_selection(&mut owners, [0x81, 60, 0], 2));
    assert!(belongs_to_selection(&mut owners, [0x80, 60, 0], 2));
    assert!(!belongs_to_selection(&mut owners, [0x80, 60, 0], 3));
    assert!(belongs_to_selection(&mut owners, [0xb0, 64, 0], 3));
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
