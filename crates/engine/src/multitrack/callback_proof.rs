use super::*;
use std::alloc::{GlobalAlloc, Layout, System};
use std::cell::Cell;
thread_local! { static COUNT: Cell<Option<usize>> = const {Cell::new(None)}; }
struct CountingAllocator;
#[global_allocator]
static ALLOCATOR: CountingAllocator = CountingAllocator;
unsafe impl GlobalAlloc for CountingAllocator {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        let _ = COUNT.try_with(|c| {
            if let Some(n) = c.get() {
                c.set(Some(n + 1));
            }
        });
        unsafe { System.alloc(layout) }
    }
    unsafe fn dealloc(&self, p: *mut u8, layout: Layout) {
        let _ = COUNT.try_with(|c| {
            if let Some(n) = c.get() {
                c.set(Some(n + 1));
            }
        });
        unsafe { System.dealloc(p, layout) }
    }
    unsafe fn realloc(&self, p: *mut u8, layout: Layout, size: usize) -> *mut u8 {
        let _ = COUNT.try_with(|c| {
            if let Some(n) = c.get() {
                c.set(Some(n + 1));
            }
        });
        unsafe { System.realloc(p, layout, size) }
    }
}
fn prepared(latencies: &[u32]) -> Mix {
    prepared_signal(
        latencies,
        |frame| if frame == 37 { [0.125; 2] } else { [0.0; 2] },
    )
}

fn prepared_signal(latencies: &[u32], signal: impl Fn(usize) -> Frame) -> Mix {
    let clock = Arc::new(Clock::new());
    let mut readers = Vec::new();
    let maximum = *latencies.iter().max().unwrap();
    for (index, latency) in latencies.iter().enumerate() {
        let (mut tx, rx) = RingBuffer::new(8);
        let stats = clock.tracks[index].clone();
        stats.active.store(true, Ordering::Relaxed);
        let mut plugin = crate::graph::Delay::new(*latency);
        let mut compensate = crate::graph::Delay::new(maximum - latency);
        for block in 0..6 {
            let mut frames = [[0.0; 2]; BLOCK];
            for (offset, frame) in frames.iter_mut().enumerate() {
                let source = signal(block * BLOCK + offset);
                *frame = compensate.apply(plugin.apply(source));
            }
            tx.push(Packet {
                at: (block * BLOCK) as u64,
                epoch: 0,
                token: 0,
                transport: 0,
                frames,
            })
            .ok()
            .unwrap();
        }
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
        readers,
        clock,
        position: 0,
        channels: 4,
        pair: [2, 3],
        bound: 8,
        lead: 0,
        transport: None,
    }
}
#[test]
fn bus_output_and_send_sum_in_the_callback_without_allocation() {
    use clef_model::project::{Project, Send, Track, TrackKind};
    let track = |id, output, sends| Track {
        midi_input: Default::default(),
        colour: None,
        id,
        name: format!("Track {id}"),
        plugin: None,
        instrument_bypassed: false,
        instrument_offline: false,
        record_mode: Default::default(),
        kind: TrackKind::Instrument,
        output,
        sends,
        mix: Default::default(),
        automation: Default::default(),
        inserts: Vec::new(),
        take_lanes: Default::default(),
        state: Default::default(),
    };
    let bus = Track {
        midi_input: Default::default(),
        colour: None,
        id: 3,
        name: "Reverb".into(),
        plugin: None,
        instrument_bypassed: false,
        instrument_offline: false,
        record_mode: Default::default(),
        kind: TrackKind::Bus,
        output: None,
        sends: Vec::new(),
        mix: Default::default(),
        automation: Default::default(),
        inserts: Vec::new(),
        take_lanes: Default::default(),
        state: Default::default(),
    };
    let mut project = Project::default();
    project.tracks.push(track(1, Some(3), Vec::new()));
    project.tracks.push(bus);
    project.tracks[1].mix.level.fader = -60;
    project.next_id = 4;

    let mut mix = prepared(&[0]);
    mix.clock.tracks[0].id.store(1, Ordering::Release);
    mix.mixer.settings = PreparedMix::new(&project, None);
    mix.mixer.ramp_samples = 1;
    let mut output = vec![0.0; 400 * 4];
    COUNT.with(|counter| counter.set(Some(0)));
    mix.fill(&mut output, 0);
    assert_eq!(COUNT.with(|counter| counter.replace(None)), Some(0));
    let gain = 10.0_f32.powf(-0.3);
    let expected = 0.125 * gain;
    assert!((output[37 * 4 + 2] - expected).abs() < 1e-6);
    assert!((output[37 * 4 + 3] - expected).abs() < 1e-6);

    project.tracks[0].output = None;
    project.tracks[0].sends = vec![Send {
        id: 5,
        target: 3,
        level: 0,
        pre: false,
        enabled: true,
    }];
    project.next_id = 6;
    let mut mix = prepared(&[0]);
    mix.clock.tracks[0].id.store(1, Ordering::Release);
    mix.mixer.settings = PreparedMix::new(&project, None);
    mix.mixer.ramp_samples = 1;
    let mut output = vec![0.0; 400 * 4];
    mix.fill(&mut output, 0);
    let expected = 0.125 + 0.125 * gain;
    assert!((output[37 * 4 + 2] - expected).abs() < 1e-6);
    assert!((output[37 * 4 + 3] - expected).abs() < 1e-6);
}

#[test]
fn independent_latency_paths_align_across_driver_partitions_without_callback_allocation() {
    for latencies in [&[0, 257][..], &[17, 0, 257][..]] {
        let mut expected = None;
        for partition in [1, 73, 128, 511] {
            let mut mix = prepared(latencies);
            let mut output = vec![0.0; 768 * 4];
            COUNT.with(|c| c.set(Some(0)));
            for chunk in output.chunks_mut(partition * 4) {
                mix.fill(chunk, 0);
            }
            let count = COUNT.with(|c| c.replace(None).unwrap());
            assert_eq!(count, 0);
            assert!(
                mix.readers
                    .iter()
                    .all(|r| r.stats.stale.load(Ordering::Relaxed) == 0)
            );
            assert_eq!(output[(37 + 257) * 4 + 2], 0.125 * latencies.len() as f32);
            assert!(
                output
                    .iter()
                    .enumerate()
                    .all(|(i, v)| i / 4 == 294 && i % 4 >= 2 || *v == 0.0)
            );
            if let Some(expected) = &expected {
                assert_eq!(&output, expected);
            } else {
                expected = Some(output);
            }
        }
    }
}

fn bus_project(trim: i16) -> clef_model::project::Project {
    use clef_model::project::{Project, Track, TrackKind};
    let track = |id, kind, output| Track {
        midi_input: Default::default(),
        colour: None,
        id,
        name: format!("Track {id}"),
        plugin: None,
        instrument_bypassed: false,
        instrument_offline: false,
        record_mode: Default::default(),
        kind,
        output,
        sends: Vec::new(),
        mix: Default::default(),
        automation: Default::default(),
        inserts: Vec::new(),
        take_lanes: Default::default(),
        state: Default::default(),
    };
    let mut project = Project::default();
    project
        .tracks
        .push(track(1, TrackKind::Instrument, Some(3)));
    project.tracks.push(track(3, TrackKind::Bus, None));
    project.tracks[1].mix.trim = trim;
    project.next_id = 4;
    project
}

#[test]
fn bus_sum_restarts_every_block_when_a_callback_spans_several_blocks() {
    for partition in [400, 256, 73] {
        let mut mix = prepared(&[0]);
        mix.clock.tracks[0].id.store(1, Ordering::Release);
        mix.mixer.settings = PreparedMix::new(&bus_project(0), None);
        mix.mixer.ramp_samples = 1;
        let mut output = vec![0.0; 768 * 4];
        COUNT.with(|counter| counter.set(Some(0)));
        for chunk in output.chunks_mut(partition * 4) {
            mix.fill(chunk, 0);
        }
        assert_eq!(COUNT.with(|counter| counter.replace(None)), Some(0));
        let heard: Vec<usize> = (0..768).filter(|i| output[i * 4 + 2] != 0.0).collect();
        assert_eq!(heard, vec![37], "partition {partition}");
        assert_eq!(output[37 * 4 + 2], 0.125);
    }
}

#[test]
fn bus_gain_applies_without_bus_inserts() {
    let mut mix = prepared(&[0]);
    mix.clock.tracks[0].id.store(1, Ordering::Release);
    mix.mixer.settings = PreparedMix::new(&bus_project(-60), None);
    mix.mixer.ramp_samples = 1;
    let mut output = vec![0.0; 256 * 4];
    mix.fill(&mut output, 0);
    let expected = 0.125 * 10.0_f32.powf(-0.3);
    assert!((output[37 * 4 + 2] - expected).abs() < 1e-6);
    assert!((output[37 * 4 + 3] - expected).abs() < 1e-6);
}

#[test]
fn every_block_of_a_long_callback_gets_its_own_routing_packet() {
    let (input, mut read) = RingBuffer::<RoutingPacket>::new(8);
    let (_, output) = RingBuffer::<Packet>::new(1);
    let (mut free_send, free) = RingBuffer::<BusFrames>::new(4);
    for _ in 0..3 {
        free_send
            .push(vec![[[0.0; 2]; BLOCK]; MAX_TRACKS])
            .ok()
            .unwrap();
    }
    let mut mix = prepared(&[0]);
    mix.clock.tracks[0].id.store(1, Ordering::Release);
    mix.mixer.settings = PreparedMix::new(&bus_project(0), None);
    mix.mixer.ramp_samples = 1;
    mix.clock.master_delay.store(1, Ordering::Release);
    mix.routing = Some(RoutingInput {
        lead: 0,
        bound: 8,
        input,
        output,
        free,
        next: None,
        pending: RoutingPacket {
            at: u64::MAX,
            epoch: 0,
            transport: 0,
            direct: [[0.0; 2]; BLOCK],
            buses: vec![[[0.0; 2]; BLOCK]; MAX_TRACKS],
        },
        spare: Some(vec![[[0.0; 2]; BLOCK]; MAX_TRACKS]),
        dry: vec![DrySample::default(); 4 * BLOCK],
        hit: false,
    });
    let mut frames = vec![0.0; 3 * BLOCK * 4];
    COUNT.with(|counter| counter.set(Some(0)));
    mix.fill(&mut frames, 0);
    assert_eq!(COUNT.with(|counter| counter.replace(None)), Some(0));
    let packets: Vec<_> = std::iter::from_fn(|| read.pop().ok()).collect();
    assert_eq!(
        packets.iter().map(|packet| packet.at).collect::<Vec<_>>(),
        vec![0, BLOCK as u64, 2 * BLOCK as u64]
    );
    // The impulse at frame 37 reaches the bus once, in the first block only.
    assert_eq!(packets[0].buses[0][37], [0.125; 2]);
    assert!(
        packets[1..]
            .iter()
            .all(|packet| packet.buses[0].iter().all(|frame| *frame == [0.0; 2]))
    );
}

#[test]
fn republishing_an_arrangement_keeps_the_plans_of_unchanged_tracks() {
    use clef_model::{midi::Clip, timeline::Timeline};
    use std::collections::BTreeMap;
    let clip: Clip =
        serde_json::from_str(r#"{"start":0,"end":960,"takes":[],"sections":[]}"#).unwrap();
    let map = || SampleMap::new(&Timeline::default(), 48_000).unwrap();
    let mut published = PublishedArrangement::default();
    let mut tracks = BTreeMap::from([(1, Vec::new()), (2, Vec::new())]);
    let first = published.prepare(&HashMap::new(), &tracks, map()).unwrap();
    tracks.insert(2, vec![clip]);
    let second = published.prepare(&first, &tracks, map()).unwrap();
    assert!(Arc::ptr_eq(&first[&1], &second[&1]));
    assert!(!Arc::ptr_eq(&first[&2], &second[&2]));
    let mut tempo = Timeline::default();
    tempo.changes[0].bpm = 90;
    let third = published
        .prepare(&second, &tracks, SampleMap::new(&tempo, 48_000).unwrap())
        .unwrap();
    assert!(!Arc::ptr_eq(&second[&1], &third[&1]));
}

#[test]
fn routing_packet_moves_bus_buffers_through_the_handoff() {
    let (input, mut read) = RingBuffer::<RoutingPacket>::new(2);
    let (_, output) = RingBuffer::<Packet>::new(1);
    let (mut free_send, free) = RingBuffer::<BusFrames>::new(2);
    free_send.push(vec![[[0.0; 2]; BLOCK]; 2]).ok().unwrap();
    let mut routing = RoutingInput {
        lead: 0,
        bound: 2,
        input,
        output,
        free,
        next: None,
        pending: RoutingPacket {
            at: 0,
            epoch: 0,
            transport: 0,
            direct: [[0.0; 2]; BLOCK],
            buses: vec![[[0.0; 2]; BLOCK]; 2],
        },
        spare: Some(vec![[[0.0; 2]; BLOCK]; 2]),
        dry: Vec::new(),
        hit: false,
    };
    routing.begin(0, 1, 2, 2);
    routing.pending.direct[0] = [0.25, -0.25];
    routing.pending.buses[1][0] = [0.5, 0.5];
    routing.finish(BLOCK as u64 - 1);
    let packet = read.pop().unwrap();
    assert_eq!((packet.at, packet.epoch, packet.transport), (0, 1, 2));
    assert_eq!(packet.direct[0], [0.25, -0.25]);
    assert_eq!(packet.buses[1][0], [0.5, 0.5]);
    assert!(routing.spare.is_some() || routing.free.pop().is_ok());
}

#[test]
fn routing_handoff_fits_on_a_small_audio_thread_stack() {
    let result = std::thread::Builder::new()
        .stack_size(64 * 1024)
        .spawn(|| {
            let (input, mut read) = RingBuffer::<RoutingPacket>::new(2);
            let (_, output) = RingBuffer::<Packet>::new(1);
            let (mut free_send, free) = RingBuffer::<BusFrames>::new(2);
            free_send
                .push(vec![[[0.0; 2]; BLOCK]; MAX_TRACKS])
                .ok()
                .unwrap();
            let mut routing = RoutingInput {
                lead: 0,
                bound: 2,
                input,
                output,
                free,
                next: None,
                pending: RoutingPacket {
                    at: 0,
                    epoch: 0,
                    transport: 0,
                    direct: [[0.0; 2]; BLOCK],
                    buses: vec![[[0.0; 2]; BLOCK]; MAX_TRACKS],
                },
                spare: Some(vec![[[0.0; 2]; BLOCK]; MAX_TRACKS]),
                dry: Vec::new(),
                hit: false,
            };
            routing.begin(0, 1, 2, 1);
            routing.finish(BLOCK as u64 - 1);
            read.pop().is_ok()
        })
        .unwrap()
        .join()
        .unwrap();
    assert!(result);
}

#[test]
fn master_handoff_keeps_the_dry_signal_aligned_and_drops_late_wet_blocks() {
    let clock = Clock::new();
    let (input, _read) = RingBuffer::new(8);
    let (mut write, output) = RingBuffer::new(8);
    let (_, free) = RingBuffer::<BusFrames>::new(1);
    let lead = 2 * BLOCK as u64;
    clock.master_delay.store(lead as u32 + 1, Ordering::Release);
    let mut master = RoutingInput {
        lead,
        bound: 8,
        input,
        output,
        free,
        next: None,
        pending: RoutingPacket {
            at: 0,
            epoch: 0,
            transport: 0,
            direct: [[0.0; 2]; BLOCK],
            buses: Vec::new(),
        },
        spare: Some(Vec::new()),
        dry: vec![DrySample::default(); lead as usize + BLOCK],
        hit: false,
    };
    let mut heard = [[0.0; 2]; 4 * BLOCK];
    COUNT.with(|counter| counter.set(Some(0)));
    for (i, out) in heard.iter_mut().enumerate() {
        if i as u64 == lead + 1 {
            assert!(
                write
                    .push(Packet {
                        at: lead,
                        epoch: 2,
                        token: 0,
                        transport: 1,
                        frames: [[1.0; 2]; BLOCK],
                    })
                    .is_ok()
            );
        }
        let source = if i == 0 { [0.5, -0.25] } else { [0.0; 2] };
        *out = master.process(source, i as u64, 2, 1, &clock);
    }
    let allocations = COUNT.with(|counter| counter.replace(None).unwrap());
    assert_eq!(allocations, 0);
    assert_eq!(heard[lead as usize + 1], [0.5, -0.25]);
    assert_eq!(heard.iter().filter(|&&frame| frame != [0.0; 2]).count(), 1);
}

#[test]
fn mixed_aligned_tracks_publish_post_fader_peaks_without_allocating() {
    use clef_model::project::{Project, Track};
    let mut mix = prepared(&[0, 257]);
    let mut project = Project::default();
    for id in 1..=2 {
        mix.clock.tracks[(id - 1) as usize]
            .id
            .store(id, Ordering::Release);
        project.tracks.push(Track {
            midi_input: Default::default(),
            colour: None,
            id,
            name: format!("Instrument {id}"),
            plugin: None,
            instrument_bypassed: false,
            instrument_offline: false,
            record_mode: Default::default(),
            inserts: Vec::new(),
            take_lanes: Default::default(),
            kind: Default::default(),
            output: None,
            sends: Vec::new(),
            mix: Default::default(),
            automation: Default::default(),
            state: Default::default(),
        });
    }
    project.tracks[0].mix.solo = true;
    project.tracks[0].mix.level.pan = -100;
    project.master.fader = -60;
    let (mut send, receive) = RingBuffer::new(2);
    assert!(send.push(PreparedMix::new(&project, None)).is_ok());
    mix.mixer.incoming = Some(receive);
    let mut frames = [0.0; 384 * 4];
    COUNT.with(|c| c.set(Some(0)));
    mix.fill(&mut frames, 0);
    assert_eq!(COUNT.with(|c| c.replace(None)), Some(0));
    assert_eq!(mix.clock.tracks[0].take_meter(), [0.125, 0.0]);
    assert_eq!(mix.clock.tracks[1].take_meter(), [0.0; 2]);
    let output = 0.125 * 10.0_f32.powf(-0.3);
    assert_eq!(mix.clock.take_master_meter(), [output, 0.0]);
    assert_eq!(&frames[(37 + 257) * 4..][..4], &[0.0, 0.0, output, 0.0]);
}
#[test]
fn callback_applies_held_volume_and_pan_through_a_loop_without_allocating() {
    use clef_model::{
        mixer::automation::{Parameter, Point},
        project::{Project, Track},
    };
    let mut mix = prepared_signal(&[0], |_| [0.125; 2]);
    mix.clock.tracks[0].id.store(1, Ordering::Release);
    let mut project = Project::default();
    project.tracks.push(Track {
        id: 1,
        name: "Automation source".into(),
        plugin: None,
        state: Default::default(),
        midi_input: Default::default(),
        colour: None,
        instrument_bypassed: false,
        instrument_offline: false,
        record_mode: Default::default(),
        take_lanes: Default::default(),
        kind: Default::default(),
        output: None,
        sends: Vec::new(),
        mix: Default::default(),
        automation: Default::default(),
        inserts: Vec::new(),
    });
    for (parameter, value) in [(Parameter::Volume, -60), (Parameter::Pan, 100)] {
        project.tracks[0]
            .automation
            .lane_mut(parameter)
            .replace(
                parameter,
                vec![Point { tick: 1, value: 0 }, Point { tick: 2, value }],
            )
            .unwrap();
    }
    project.timeline.looping = true;
    project.timeline.loop_range = [0, 8];
    let loop_end = SampleMap::new(&project.timeline, 48_000)
        .unwrap()
        .sample_at(8) as usize;
    let (mut transport, renderer) =
        Renderer::new(Prepared::new(&project.timeline, 48_000).unwrap(), 0);
    transport.send(crate::transport::Command::Play).unwrap();
    mix.transport = Some(renderer);
    mix.mixer.settings = PreparedMix::new(&project, None);
    let (mut publisher, receiver) = automation::channel();
    publisher.update(&project, 48_000);
    publisher.flush();
    mix.mixer.automation = Some(receiver);
    let mut output = [0.0_f32; 384 * 4];
    COUNT.with(|c| c.set(Some(0)));
    mix.fill(&mut output, 0);
    assert_eq!(COUNT.with(|c| c.replace(None)), Some(0));
    publisher.flush();
    let frame = |index: usize| &output[index * 4..][..4];
    assert_eq!(frame(0), &[0.0, 0.0, 0.125, 0.125]);
    assert_eq!(frame(loop_end), frame(0));
    assert_eq!(frame(80), &[0.0, 0.0, 0.0, 0.125 * 10.0_f32.powf(-0.3)]);
    assert_eq!(frame(loop_end + 80), frame(80));
}

#[test]
fn click_wraps_on_sample_and_only_feeds_the_selected_pair_without_allocating() {
    use crate::transport::Command;
    use clef_model::timeline::Timeline;
    let timing = Timeline {
        click: true,
        looping: true,
        loop_range: [0, 9],
        ..Default::default()
    };
    for master_pan in [0, -100] {
        let (mut control, renderer) = Renderer::new(Prepared::new(&timing, 48_000).unwrap(), 0);
        let mut mix = prepared(&[0]);
        mix.readers.clear();
        let project = clef_model::project::Project {
            master: clef_model::mixer::Level {
                pan: master_pan,
                ..Default::default()
            },
            ..Default::default()
        };
        mix.mixer.settings = PreparedMix::new(&project, None);
        mix.transport = Some(renderer);
        control.send(Command::Play).unwrap();
        let mut output = [0.0; 612 * 4];
        COUNT.with(|c| c.set(Some(0)));
        for chunk in output.chunks_mut(83 * 4) {
            mix.fill(chunk, 0);
        }
        let allocations = COUNT.with(|c| c.replace(None).unwrap());
        assert_eq!(allocations, 0);
        for frame in output.as_chunks::<4>().0 {
            assert_eq!(&frame[..2], &[0.0; 2]);
            assert_eq!(frame[3], if master_pan == 0 { frame[2] } else { 0.0 });
        }
        for wrapped in [0, 225, 450] {
            assert_eq!(output[wrapped * 4 + 2], 0.20);
        }
        control.send(Command::Stop).unwrap();
        let mut fade = vec![0.0; 612 * 4];
        mix.fill(&mut fade, 0);
        assert!(fade[240 * 4..].iter().all(|sample| *sample == 0.0));
    }
}
#[test]
fn only_a_discontinuity_while_playing_discards_rendered_audio() {
    use crate::transport::Command;
    let timing = Timeline::default();
    let (mut control, renderer) = Renderer::new(Prepared::new(&timing, 48_000).unwrap(), 0);
    let mut mix = prepared(&[0]);
    mix.lead = 512;
    mix.readers.clear();
    mix.transport = Some(renderer);
    mix.clock.capturing.set(&[1]);
    let mut output = [0.0; 64 * 4];
    let validity = |mix: &Mix| mix.clock.playback_generation.load(Ordering::Acquire);
    mix.fill(&mut output, 17);
    let stopped = validity(&mix);
    control.send(Command::Play).unwrap();
    for _ in 0..16 {
        mix.fill(&mut output, 17);
    }
    assert_eq!(validity(&mix), stopped, "Play keeps stopped tails");
    control.send(Command::Locate(960)).unwrap();
    mix.fill(&mut output, 17);
    let located = validity(&mix);
    assert!(
        located > stopped,
        "Locate while playing discards stale audio"
    );
    for _ in 0..16 {
        mix.fill(&mut output, 17);
    }
    control.send(Command::Stop).unwrap();
    mix.fill(&mut output, 17);
    assert_eq!(validity(&mix), located, "Stop keeps rendered tails");
    control.send(Command::Stop).unwrap();
    mix.fill(&mut output, 17);
    assert_eq!(mix.clock.panics.load(Ordering::Acquire), 1);
    assert_eq!(validity(&mix), located);
}

#[test]
fn recording_clock_and_stop_keep_rendered_tail_packets_without_allocating() {
    use crate::transport::Command;
    let timing = Timeline::default();
    let (mut control, renderer) = Renderer::new(Prepared::new(&timing, 48_000).unwrap(), 0);
    let mut mix = prepared(&[0]);
    mix.lead = 512;
    mix.readers.clear();
    mix.transport = Some(renderer);
    mix.clock.capturing.set(&[1]);
    let mut output = [0.0; 64 * 4];
    control.send(Command::Record).unwrap();
    COUNT.with(|counter| counter.set(Some(0)));
    mix.fill(&mut output, 17);
    let recording = mix.clock.record_window.get().unwrap();
    for _ in 0..15 {
        mix.fill(&mut output, 17);
    }
    let allocations = COUNT.with(|counter| counter.replace(None).unwrap());
    assert_eq!(allocations, 0);
    control.send(Command::Stop).unwrap();
    let old_generation = recording.generation;
    let (mut audio, pending) = RingBuffer::new(2);
    audio
        .push(Packet {
            at: mix.position,
            epoch: 0,
            token: 1,
            transport: old_generation,
            frames: [[0.5; 2]; BLOCK],
        })
        .ok()
        .unwrap();
    let track = mix.clock.tracks[0].clone();
    track.active.store(true, Ordering::Relaxed);
    track.token.store(1, Ordering::Relaxed);
    // The queue fixture is prepared outside the measured callback.
    mix.readers.push(Reader {
        mix: ChannelMix::default(),
        used: false,
        epoch: 0,
        token: 0,
        transitioning: true,
        queue: pending,
        next: None,
        stats: track,
    });
    let validity = mix.clock.playback_generation.load(Ordering::Acquire);
    COUNT.with(|counter| counter.set(Some(0)));
    let stop = mix.position;
    mix.fill(&mut output, 17);
    let allocations = COUNT.with(|counter| counter.replace(None).unwrap());
    assert_eq!(allocations, 0);
    assert_eq!(recording.start, 512 + 2 * BLOCK as u64);
    assert_eq!(mix.clock.record_end.load(Ordering::Acquire), stop - 17);
    // Stop keeps the stream contiguous: the block rendered before it still plays.
    assert_eq!(
        mix.clock.playback_generation.load(Ordering::Acquire),
        validity
    );
    assert!(
        output
            .as_chunks::<4>()
            .0
            .iter()
            .all(|frame| frame[2] != 0.0 && frame[3] != 0.0),
        "the pre-Stop block is played, not flushed"
    );
    let mut fade = vec![0.0; 1024 * 4];
    mix.fill(&mut fade, 17);
    let mut settle = vec![0.0; 256 * 4];
    mix.fill(&mut settle, 17);
    assert!(settle.iter().all(|sample| *sample == 0.0));
}

#[test]
fn a_failed_path_contributes_silence_while_healthy_paths_keep_their_samples() {
    let mut mix = prepared(&[0, 257, 17]);
    let mut prefix = vec![0.0; 257 * 4];
    mix.fill(&mut prefix, 0);
    mix.clock.tracks[0].failed.store(true, Ordering::Release);
    let mut output = vec![0.0; BLOCK * 4];
    COUNT.with(|c| c.set(Some(0)));
    mix.fill(&mut output, 0);
    let allocations = COUNT.with(|c| c.replace(None).unwrap());
    assert_eq!(allocations, 0);
    assert_eq!(output[37 * 4 + 2], 0.25);
    assert!(mix.clock.tracks[0].misses.load(Ordering::Relaxed) == 0);
}

#[test]
fn scheduler_overflow_emits_the_prepared_panic_without_allocating() {
    use crate::protocol::{MAX_EVENTS, Midi};
    use crate::recording::Scheduler;
    let mut scheduler = Scheduler::new();
    for _ in 0..=MAX_EVENTS {
        scheduler.live(Midi {
            offset: 0,
            bytes: [0x90, 60, 100],
        });
    }
    let mut events = Vec::with_capacity(MAX_EVENTS);
    COUNT.with(|counter| counter.set(Some(0)));
    assert!(scheduler.render(&mut events));
    let allocations = COUNT.with(|counter| counter.replace(None).unwrap());
    assert_eq!(allocations, 0);
    assert_eq!(events.len(), 48);
    assert!(events.iter().any(|event| event.bytes == [0xb0, 123, 0]));
    assert!(
        events
            .iter()
            .all(|event| event.bytes[0] & 0xf0 == 0xb0 && event.bytes[2] == 0)
    );
}

/// T53 R12: routing one message to several listening and capturing tracks, its release to
/// their owners, and a controller, do not allocate or free.
#[test]
fn t53_routing_to_several_armed_tracks_does_not_allocate() {
    let clock = Arc::new(Clock::new());
    let mut senders = Vec::new();
    let mut queues = Vec::new();
    for (slot, stats) in clock.tracks.iter().enumerate() {
        stats.id.store(slot as u64 + 1, Ordering::Relaxed);
        stats.active.store(true, Ordering::Relaxed);
        let (tx, rx) = RingBuffer::new(8);
        senders.push(tx);
        queues.push(rx);
    }
    let (capture_tx, mut capture) = RingBuffer::new(MAX_CAPTURE_MESSAGES);
    let mut router = midi_input::MidiRouter::new(clock.clone(), senders, capture_tx);
    let listeners: Vec<_> = (1..=MAX_TRACKS as u64)
        .map(|id| Listener {
            id,
            route: LiveRoute::ALL,
        })
        .collect();
    clock.set_listeners(&listeners);
    let ids: Vec<u64> = (1..=MAX_TRACKS as u64).collect();
    clock.capturing.set(&ids);
    clock.capture_epoch.fetch_add(1, Ordering::SeqCst);
    COUNT.with(|counter| counter.set(Some(0)));
    router.route(3, &[0x90, 60, 100], |_| Some((64, 0)));
    router.route(3, &[0xb0, 64, 127], |_| Some((65, 0)));
    router.route(3, &[0x80, 60, 0], |_| Some((66, 0)));
    assert_eq!(COUNT.with(|counter| counter.replace(None)), Some(0));
    assert_eq!(queues[MAX_TRACKS - 1].slots(), 3);
    let mut count = 0;
    while capture.pop().is_ok() {
        count += 1;
    }
    assert_eq!(count, 3 * MAX_TRACKS);
}
