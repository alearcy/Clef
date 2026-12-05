use super::*;

impl Session {
    pub(crate) fn media_package(&self) -> Option<PathBuf> {
        self.view.media_package()
    }
    /// T14 R25/R26: give every audio track a disk broker while audio runs, and publish what
    /// each one plays. Missing media and media at another rate than the device play silence.
    pub(crate) fn sync_audio_tracks(&mut self) -> Result<()> {
        let tracks = &self.view.project.tracks;
        self.view
            .audio_armed
            .retain(|id| tracks.iter().any(|t| t.id == *id && t.is_audio()));
        let Some(engine) = self.engine.as_mut() else {
            self.view.unavailable_media.clear();
            self.view.monitoring.clear();
            self.view.input_channels = 0;
            return Ok(());
        };
        let rate = engine.rate();
        let project = &self.view.project;
        let audio: Vec<_> = project
            .tracks
            .iter()
            .filter_map(|track| Some((track.id, track.kind.audio()?.format)))
            .collect();
        let gone: Vec<u64> = self
            .audio_brokers
            .keys()
            .filter(|id| !audio.iter().any(|(track, _)| track == *id))
            .copied()
            .collect();
        let mut error = None;
        for id in gone {
            if let Some(broker) = self.audio_brokers.remove(&id)
                && let Err(e) = engine.detach_audio(broker)
            {
                error = Some(e);
            }
        }
        for (id, _) in &audio {
            if !self.audio_brokers.contains_key(id) {
                match engine.attach_audio(*id) {
                    Ok(broker) => {
                        self.audio_brokers.insert(*id, broker);
                    }
                    Err(e) => error = Some(e),
                }
            }
        }
        let parts = project.audio_parts.clone();
        self.view.unavailable_media = parts
            .media
            .iter()
            .filter(|media| media.rate != rate)
            .map(|media| media.id)
            .collect();
        let folder = self
            .view
            .media_package()
            .map(|package| package.join(clef_model::project::PACKAGE_AUDIO));
        let (missing, unavailable) = (&self.view.missing_media, &self.view.unavailable_media);
        let resolve = |id: u64| {
            let media = parts.media(id)?;
            if missing.contains(&id) || unavailable.contains(&id) {
                return None;
            }
            Some(clef_engine::disk::Source {
                path: folder.as_ref()?.join(&media.file),
                channels: media.channels,
                frames: media.frames,
            })
        };
        let recording = self.audio_recording.as_ref();
        let tracks: Vec<_> = audio
            .iter()
            .map(|&(id, format)| {
                (
                    id,
                    clef_engine::disk::TrackParts {
                        format,
                        parts: &parts,
                        track: id,
                        anti_click: self.view.anti_click,
                        solo: self.view.solo_takes.get(&id).copied(),
                        media: &resolve,
                        silence: recording
                            .filter(|recording| recording.tracks.contains(&id))
                            .map(|recording| recording.silence),
                    },
                )
            })
            .collect();
        if let Err(e) = engine.set_audio(&project.timeline, &tracks) {
            error = Some(e);
        }
        // T14 R13/R15/R16: monitor on the low-latency path when the track has no inserts,
        // else through its inserts (hybrid decision); an input the device lacks is unavailable.
        let channels = engine.input_channels().unwrap_or(0);
        self.view.input_channels = channels;
        let stopped = self.view.transport.phase == TransportPhase::Stopped;
        self.view.unavailable_inputs.clear();
        self.view.monitoring.clear();
        for track in &project.tracks {
            let Some(audio) = track.kind.audio() else {
                continue;
            };
            let width = usize::from(audio.format.channels());
            let input = audio
                .input
                .filter(|channel| usize::from(*channel) + width <= channels);
            if audio.input.is_some() && input.is_none() {
                self.view.unavailable_inputs.insert(track.id);
            }
            let armed = self.view.audio_armed.contains(&track.id);
            let listening = match audio.monitor {
                clef_model::project::Monitor::Off => false,
                clef_model::project::Monitor::On => true,
                clef_model::project::Monitor::Auto => armed && (stopped || self.view.recording),
            };
            let source = input
                .filter(|_| listening)
                .map(|channel| (channel, width == 2));
            let through_inserts = !track.inserts.is_empty();
            engine.set_monitor(track.id, source.filter(|_| !through_inserts));
            engine.set_monitor_inserts(track.id, source.filter(|_| through_inserts));
            if source.is_some() {
                let latency = engine.monitor_latency(through_inserts).unwrap_or(0);
                self.view.monitoring.insert(
                    track.id,
                    (latency * 10_000 / u64::from(engine.rate().max(1))) as u32,
                );
            }
        }
        error.map_or(Ok(()), Err)
    }
    /// T14 U5: add `count` audio tracks in `format`, each on the next unused input when
    /// `next_free` (consecutive channels or pairs; none once the device's inputs run out).
    pub(crate) fn add_audio_tracks(
        &mut self,
        count: usize,
        name: &str,
        format: clef_model::project::ChannelFormat,
        next_free: bool,
    ) -> Result<()> {
        let width = u16::from(format.channels());
        let mut used: std::collections::BTreeSet<u16> = self
            .view
            .project
            .tracks
            .iter()
            .filter_map(|track| track.kind.audio())
            .filter_map(|audio| Some((audio.input?, u16::from(audio.format.channels()))))
            .flat_map(|(channel, width)| channel..channel + width)
            .collect();
        // Without a running input the channel count is unknown; take the next channels anyway.
        let limit = if self.view.input_channels == 0 {
            4096
        } else {
            self.view.input_channels as u16
        };
        let inputs: Vec<Option<u16>> = (0..count)
            .map(|_| {
                if !next_free {
                    return None;
                }
                let channel = (0..limit.saturating_sub(width - 1))
                    .step_by(usize::from(width))
                    .find(|&channel| (channel..channel + width).all(|c| !used.contains(&c)))?;
                used.extend(channel..channel + width);
                Some(channel)
            })
            .collect();
        if count == 0 {
            return Err("Choose at least one track.".into());
        }
        if self.view.project.tracks.len() + count > crate::project::MAX_TRACKS {
            return Err(format!(
                "Only {} more tracks fit in this project.",
                crate::project::MAX_TRACKS.saturating_sub(self.view.project.tracks.len())
            )
            .into());
        }
        let name = name.trim();
        for (number, input) in (1..=count).zip(inputs) {
            let label = match (name.is_empty(), count) {
                (true, _) => None,
                (false, 1) => Some(name.to_owned()),
                (false, _) => Some(format!("{name} {number}")),
            };
            let kind = TrackKind::Audio(clef_model::project::AudioTrack {
                format,
                input,
                ..Default::default()
            });
            self.add_source(kind, label)?;
        }
        Ok(())
    }
    /// T53: change an instrument track's MIDI input route (R2, R11). Live MIDI follows it at
    /// once; during a record pass the route of an armed track is fixed.
    pub(crate) fn set_midi_input(
        &mut self,
        id: u64,
        after: clef_model::project::MidiRoute,
    ) -> Result<()> {
        after.validate()?;
        let index = self
            .view
            .project
            .tracks
            .iter()
            .position(|track| track.id == id)
            .ok_or("Track is unavailable.")?;
        let track = &self.view.project.tracks[index];
        if !track.is_instrument() {
            return Err("Only instrument tracks have a MIDI input.".into());
        }
        if self.view.recording && self.view.armed.contains(&id) {
            return Err("Stop recording before changing the armed track's MIDI input.".into());
        }
        let before = track.midi_input.clone();
        if before == after {
            return Ok(());
        }
        self.view.project.tracks[index].midi_input = after.clone();
        self.record_edit(Edit::MidiInput { id, before, after });
        self.update_live_target();
        Ok(())
    }
    /// T14: change an audio track's settings (R10, R14, R15).
    pub(crate) fn set_audio_track(
        &mut self,
        id: u64,
        after: clef_model::project::AudioTrack,
    ) -> Result<()> {
        let index = self
            .view
            .project
            .tracks
            .iter()
            .position(|track| track.id == id)
            .ok_or("Track is unavailable.")?;
        let before = self.view.project.tracks[index]
            .kind
            .audio()
            .ok_or("Only audio tracks have an audio input.")?;
        if after.input.is_some_and(|channel| channel >= 4096) {
            return Err("Invalid audio input.".into());
        }
        if before == after {
            return Ok(());
        }
        self.view.project.tracks[index].kind = TrackKind::Audio(after);
        self.record_edit(Edit::AudioTrack { id, before, after });
        Ok(())
    }
    /// T14 R17: re-read the monitor latency of the monitoring tracks (it settles once the
    /// device reports its timing), at the volatile diagnostics cadence.
    pub(crate) fn refresh_monitor_latency(&mut self) {
        let Some(engine) = &self.engine else {
            return;
        };
        let rate = u64::from(engine.rate().max(1));
        for (id, tenths) in &mut self.view.monitoring {
            let through_inserts = self
                .view
                .project
                .tracks
                .iter()
                .any(|track| track.id == *id && !track.inserts.is_empty());
            if let Some(latency) = engine.monitor_latency(through_inserts) {
                *tenths = (latency * 10_000 / rate) as u32;
            }
        }
    }
    /// T14: stop the audio tracks' brokers before the engine goes away.
    pub(crate) fn detach_audio_tracks(&mut self) {
        if let Some(engine) = self.engine.as_mut() {
            for (_, broker) in self.audio_brokers.drain() {
                let _ = engine.detach_audio(broker);
            }
        }
        self.audio_brokers.clear();
    }
    /// T14 R31: list the media whose file is absent; without a package every media is missing.
    /// Also lists interrupted recordings (R8).
    pub(crate) fn refresh_missing_media(&mut self) {
        self.refresh_interrupted();
        let parts = &self.view.project.audio_parts;
        self.view.missing_media = match self.media_package() {
            Some(package) => parts.missing(&package),
            None => parts.media.iter().map(|media| media.id).collect(),
        };
    }
}
