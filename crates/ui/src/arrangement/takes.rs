use super::*;

use crate::theme::lane::{
    CUT_TARGET, TAKE_HEIGHT_STEP as TAKE_LANE_HEIGHT_STEP, TAKE_SEAM as TAKE_LANE_SEAM,
};

#[derive(Clone, Debug)]
pub enum TakeAction {
    Comp {
        track: u64,
        lane: usize,
        edit: CompEdit,
    },
    TakeToNewTrack {
        track: u64,
        lane: usize,
    },
    View {
        track: u64,
        lanes: TakeLanes,
    },
    EditTake {
        track: u64,
        lane: usize,
        clip: Option<ClipId>,
    },
    /// T27: move an audio comp cut to `tick`.
    AudioCut {
        track: u64,
        part: u64,
        cut: usize,
        tick: u64,
    },
    /// T27 U6: slip take `lane` of `part` by the frames between ticks `from` and `to`.
    AudioSlip {
        track: u64,
        lane: usize,
        part: u64,
        from: u64,
        to: u64,
    },
    /// T27: an audio lane's take gain in tenths of a dB.
    AudioGain {
        track: u64,
        lane: usize,
        gain: i16,
    },
    /// T27: toggle Solo Take on an audio lane.
    AudioSolo {
        track: u64,
        lane: usize,
    },
    /// T27: a lane menu command for the focused audio lane.
    AudioCommand(Command),
}

#[derive(Clone, Copy)]
pub struct TakeLaneRow {
    pub track: u64,
    pub lane: usize,
    pub header: Rect,
    pub band: Rect,
}

pub struct TakeLaneInput<'a> {
    pub viewport: &'a Viewport,
    pub timeline: &'a Timeline,
    pub arrangement: &'a Arrangement,
    pub track: &'a Track,
    pub row: TakeLaneRow,
    pub enabled: bool,
    /// T27: an audio track's lane content; `None` for a MIDI track.
    pub audio: Option<AudioLane<'a>>,
}

/// T27 U4: what an audio take lane shows and edits.
pub struct AudioLane<'a> {
    /// The take's audio, split where the comp plays it, with each file's peaks and rate.
    pub strips: Vec<(
        crate::audio_takes::Strip,
        Option<&'a clef_session::Peaks>,
        u32,
    )>,
    /// The parts holding the take: (part, start tick, end tick).
    pub parts: Vec<(u64, u64, u64)>,
    /// Where the comp plays the take, in ticks.
    pub active: Vec<[u64; 2]>,
    /// The comp cuts next to the take: (part, section index, tick, lower tick, upper tick).
    pub cuts: Vec<(u64, usize, u64, u64, u64)>,
    /// The take gain (tenths of a dB), whether this lane is soloed, and the linked tracks.
    pub gain: i16,
    pub solo: bool,
    /// Another lane of the track is soloed: this lane's comp sections draw dimmed.
    pub other_solo: bool,
    pub linked: usize,
}

#[derive(Clone, Copy)]
pub(super) enum TakeDrag {
    Comp {
        track: u64,
        lane: usize,
        anchor: u64,
        current: u64,
    },
    Cut {
        track: u64,
        lane: usize,
        clip: ClipId,
        from: u64,
        current: u64,
        lower: u64,
        upper: u64,
    },
    Height {
        track: u64,
        lane: usize,
        start: f32,
        height: u16,
        pointer: f32,
    },
    /// T27: a comp cut of an audio part dragged on a lane.
    AudioCut {
        part: u64,
        cut: usize,
        from: u64,
        current: u64,
        lower: u64,
        upper: u64,
    },
    /// T27 U6: Cmd-drag slipping a take inside its part.
    Slip {
        part: u64,
        anchor: u64,
        current: u64,
    },
}

impl ArrangementUi {
    pub fn take_count(arrangement: &Arrangement, track: u64) -> usize {
        arrangement
            .clips(track)
            .iter()
            .map(|clip| clip.takes.len())
            .max()
            .unwrap_or(0)
    }

    pub fn focused_take_lane(&self) -> Option<(u64, usize)> {
        self.focused_lane
    }

    pub fn take_lane_target(&self) -> Option<(u64, usize, Option<ClipId>)> {
        self.focused_lane
            .map(|(track, lane)| (track, lane, self.focused_take_clip))
    }

    pub fn begin_take_rename(&mut self, track: u64, lane: usize, name: String) {
        self.focused_lane = Some((track, lane));
        self.lane_rename = Some((track, lane));
        self.lane_name = name;
    }

    pub fn take_lane(&mut self, ui: &mut Ui, input: TakeLaneInput<'_>) -> Option<TakeAction> {
        let TakeLaneInput {
            viewport,
            timeline,
            arrangement,
            track,
            row,
            enabled,
            audio,
        } = input;
        if self.take_drag.is_some() && ui.input_mut(|i| i.consume_key(Modifiers::NONE, Key::Escape))
        {
            self.take_drag = None;
        }
        let mut action = None;
        let clips = arrangement.clips(row.track);
        let name = track.take_lanes.name(row.lane);
        let active_ranges: Vec<[u64; 2]> = match &audio {
            Some(audio) => audio.active.clone(),
            None => clips
                .iter()
                .filter(|clip| row.lane < clip.takes.len())
                .flat_map(|clip| clip.take_active_ranges(clip.takes[row.lane].id))
                .collect(),
        };
        let painter = ui.painter();
        crate::primitives::timeline::take::header_fill(painter, row.header);
        let pointer = ui.input(|i| i.pointer.interact_pos());
        if let Some(audio) = &audio {
            action = self.audio_band(ui, (viewport, timeline), track, row, enabled, audio);
        }
        let painter = ui.painter();
        if audio.is_none() {
            for clip in clips {
                if row.lane >= clip.takes.len() {
                    continue;
                }
                let left = row.band.left() + viewport.x(clip.start);
                let right = row.band.left() + viewport.x(clip.end);
                let clip_rect = Rect::from_min_max(
                    egui::pos2(left.max(row.band.left()), row.band.top() + 1.0),
                    egui::pos2(right.min(row.band.right()), row.band.bottom() - 1.0),
                );
                if !clip_rect.is_positive() {
                    continue;
                }
                crate::primitives::timeline::take::body(painter, clip_rect);
                let id = clip.takes[row.lane].id;
                for section in &clip.sections {
                    if section.take != id {
                        continue;
                    }
                    let start = section.start.max(clip.start);
                    let end = section.end.min(clip.end);
                    if start >= end {
                        continue;
                    }
                    let rect = Rect::from_min_max(
                        egui::pos2(
                            (row.band.left() + viewport.x(start)).max(clip_rect.left()),
                            clip_rect.top(),
                        ),
                        egui::pos2(
                            (row.band.left() + viewport.x(end)).min(clip_rect.right()),
                            clip_rect.bottom(),
                        ),
                    );
                    if rect.is_positive() {
                        crate::primitives::timeline::take::section(painter, rect);
                    }
                }
                for pair in clip.sections.windows(2) {
                    if pair[0].take != id && pair[1].take != id {
                        continue;
                    }
                    let x = row.band.left() + viewport.x(pair[1].start);
                    if x > row.band.left() && x < row.band.right() {
                        crate::primitives::timeline::take::cut(painter, x, row.band);
                    }
                }
                for (rect, active) in take_note_rects(clip, row.lane, row.band, viewport) {
                    crate::primitives::timeline::take::note(painter, rect, active);
                }
            }
            let band_response = ui.interact(
                row.band,
                ui.id().with(("take lane band", row.track, row.lane)),
                if enabled {
                    Sense::click_and_drag()
                } else {
                    Sense::hover()
                },
            );
            band_response.widget_info(|| {
                egui::WidgetInfo::labeled(
                    egui::WidgetType::Other,
                    enabled,
                    format!("{} take {} lane", track.name, row.lane + 1),
                )
            });
            let clip_at = |x: f32| {
                clips.iter().find(|clip| {
                    row.lane < clip.takes.len()
                        && x >= row.band.left() + viewport.x(clip.start)
                        && x < row.band.left() + viewport.x(clip.end)
                })
            };
            if band_response.hovered()
                && let Some(pos) = pointer
            {
                if let Some(target) = cut_at(
                    timeline, clips, row.track, row.lane, row.band, viewport, pos,
                ) {
                    ui.ctx().set_cursor_icon(egui::CursorIcon::ResizeHorizontal);
                    painter.rect_filled(
                        Rect::from_min_max(
                            egui::pos2(target.x - 1.0, row.band.top()),
                            egui::pos2(target.x + 1.0, row.band.bottom()),
                        ),
                        0.0,
                        theme::ACCENT,
                    );
                } else if let Some(clip) = clip_at(pos.x) {
                    self.focused_take_clip = Some(clip.id());
                }
            }
            if band_response.drag_started_by(egui::PointerButton::Primary)
                && enabled
                && let Some(pos) = pointer
            {
                let origin = ui
                    .input(|input| input.pointer.press_origin())
                    .unwrap_or(pos);
                self.focused_lane = Some((row.track, row.lane));
                if let Some(clip) = clip_at(origin.x) {
                    self.focused_take_clip = Some(clip.id());
                }
                let raw = viewport.tick_at((origin.x - row.band.left()).max(0.0));
                if let Some(cut) = cut_at(
                    timeline, clips, row.track, row.lane, row.band, viewport, origin,
                ) {
                    let index = cut.section;
                    let clip = clips
                        .iter()
                        .find(|clip| clip.id() == cut.clip)
                        .cloned()
                        .unwrap();
                    let sections = &clip.sections;
                    let lower = if index >= 2 {
                        sections[index - 2].end
                    } else {
                        clip.start
                    };
                    let upper = sections
                        .get(index + 1)
                        .map_or(clip.source_end(), |section| section.start);
                    self.take_drag = Some(TakeDrag::Cut {
                        track: row.track,
                        lane: row.lane,
                        clip: cut.clip,
                        from: cut.tick,
                        current: cut.tick,
                        lower,
                        upper,
                    });
                } else {
                    let anchor = snap(self.settings.snap, timeline, raw);
                    self.take_drag = Some(TakeDrag::Comp {
                        track: row.track,
                        lane: row.lane,
                        anchor,
                        current: anchor,
                    });
                }
            }
            if let Some(drag) = self.take_drag
                && band_response.dragged_by(egui::PointerButton::Primary)
                && let Some(pos) = pointer
            {
                let raw = viewport.tick_at((pos.x - row.band.left()).max(0.0));
                match drag {
                    TakeDrag::Comp {
                        track,
                        lane,
                        anchor,
                        ..
                    } => {
                        let current = snap(self.settings.snap, timeline, raw);
                        self.take_drag = Some(TakeDrag::Comp {
                            track,
                            lane,
                            anchor,
                            current,
                        });
                        let start = anchor.min(current);
                        let end = anchor.max(current);
                        if start < end {
                            let rect = Rect::from_min_max(
                                egui::pos2(
                                    row.band.left() + viewport.x(start),
                                    row.band.top() + 1.0,
                                ),
                                egui::pos2(
                                    row.band.left() + viewport.x(end),
                                    row.band.bottom() - 1.0,
                                ),
                            );
                            crate::primitives::timeline::take::preview(painter, rect, true);
                            let at = timeline.position(end);
                            crate::primitives::timeline::take::drag_readout(
                                painter,
                                pos,
                                &format!("Comp take · {}.{}.{:03}", at.bar, at.beat, at.tick),
                            );
                        }
                    }
                    TakeDrag::Cut {
                        track,
                        lane,
                        clip,
                        from,
                        lower,
                        upper,
                        ..
                    } => {
                        let step = if ui.input(|input| input.modifiers.alt) {
                            1
                        } else {
                            self.settings.snap.step(timeline, from).max(1)
                        };
                        let mut current = if step == 1 {
                            raw
                        } else {
                            self.settings.snap.nearest(timeline, raw)
                        };
                        let low = lower.saturating_add(step);
                        let high = upper.saturating_sub(step);
                        if low <= high {
                            current = current.clamp(low, high);
                        }
                        self.take_drag = Some(TakeDrag::Cut {
                            track,
                            lane,
                            clip,
                            from,
                            current,
                            lower,
                            upper,
                        });
                        let x = row.band.left() + viewport.x(current);
                        crate::primitives::timeline::take::cut_handle(painter, x, row.band);
                        let at = timeline.position(current);
                        crate::primitives::timeline::take::drag_readout(
                            painter,
                            pos,
                            &format!("Cut {}.{}.{:03}", at.bar, at.beat, at.tick),
                        );
                    }
                    TakeDrag::Height { .. } | TakeDrag::AudioCut { .. } | TakeDrag::Slip { .. } => {
                    }
                }
            }
            if band_response.drag_stopped() {
                match self.take_drag.take() {
                    Some(TakeDrag::Comp {
                        track,
                        lane,
                        anchor,
                        current,
                    }) => {
                        let start = anchor.min(current);
                        let end = anchor.max(current);
                        if start < end {
                            action = Some(TakeAction::Comp {
                                track,
                                lane,
                                edit: CompEdit::SelectRange { start, end },
                            });
                        }
                    }
                    Some(TakeDrag::Cut {
                        track,
                        lane,
                        clip,
                        from,
                        current,
                        ..
                    }) if current != from => {
                        action = Some(TakeAction::Comp {
                            track,
                            lane,
                            edit: CompEdit::MoveCut {
                                clip,
                                from,
                                to: current,
                            },
                        });
                    }
                    _ => {}
                }
            }
            if band_response.double_clicked() {
                let clip = pointer
                    .and_then(|pos| clip_at(pos.x).map(Clip::id))
                    .or(self.focused_take_clip);
                self.focused_lane = Some((row.track, row.lane));
                self.focused_take_clip = clip;
                action = Some(TakeAction::EditTake {
                    track: row.track,
                    lane: row.lane,
                    clip,
                });
            } else if band_response.clicked()
                && let Some(pos) = pointer
            {
                self.focused_lane = Some((row.track, row.lane));
                if let Some(clip) = clip_at(pos.x) {
                    self.focused_take_clip = Some(clip.id());
                }
            }
        }
        let header_response = ui.interact(
            row.header,
            ui.id().with(("take lane header", row.track, row.lane)),
            if enabled {
                Sense::click()
            } else {
                Sense::hover()
            },
        );
        header_response.widget_info(|| {
            egui::WidgetInfo::labeled(
                egui::WidgetType::SelectableLabel,
                enabled,
                format!(
                    "Take {}, {}",
                    row.lane + 1,
                    plays_summary(timeline, &active_ranges)
                ),
            )
        });
        crate::primitives::timeline::take::header_stripe(painter, row.header);
        let name_rect = Rect::from_min_size(
            egui::pos2(row.header.left() + 8.0, row.header.top() + 5.0),
            egui::vec2((row.header.width() - 44.0).max(20.0), 16.0),
        );
        if self.lane_rename == Some((row.track, row.lane)) {
            // T50: the standard text field, in a scope on the name's place.
            let field = Rect::from_min_size(
                egui::pos2(name_rect.left() - 4.0, row.header.top() + 1.0),
                egui::vec2(name_rect.width() + 8.0, theme::metric::CONTROL_HEIGHT),
            );
            let id = ui.id().with(("take lane name", row.track, row.lane));
            let edit = ui
                .scope_builder(egui::UiBuilder::new().max_rect(field), |ui| {
                    crate::primitives::text_field::TextField::new(&mut self.lane_name, "Take name")
                        .id(id)
                        .width(field.width())
                        .show(ui)
                })
                .inner;
            if !edit.has_focus() {
                edit.request_focus();
            }
            let commit = ui.input(|i| i.key_pressed(Key::Enter));
            let cancel = ui.input_mut(|i| i.consume_key(Modifiers::NONE, Key::Escape));
            if commit || (edit.lost_focus() && !cancel) {
                let mut lanes = track.take_lanes.clone();
                let value: String = self.lane_name.trim().chars().take(256).collect();
                lanes.set_name(row.lane, (!value.is_empty()).then_some(value));
                self.lane_rename = None;
                action = Some(TakeAction::View {
                    track: row.track,
                    lanes,
                });
            } else if cancel {
                self.lane_rename = None;
            }
        } else {
            crate::primitives::timeline::take::name(ui.painter(), name_rect.left_center(), &name);
            if let Some(audio) = &audio {
                if let Some(next) = self.audio_lane_header(ui, track, row, enabled, audio, &name) {
                    action = Some(next);
                }
                if row.header.height() >= 64.0 {
                    crate::primitives::timeline::take::caption(
                        ui.painter(),
                        egui::pos2(name_rect.left(), row.header.top() + 54.0),
                        &plays_summary(timeline, &active_ranges),
                    );
                }
            } else if row.header.height() >= 32.0 {
                crate::primitives::timeline::take::caption(
                    ui.painter(),
                    egui::pos2(name_rect.left(), row.header.top() + 24.0),
                    &plays_summary(timeline, &active_ranges),
                );
            }
            let name_hit = Rect::from_min_max(
                name_rect.left_top(),
                egui::pos2(
                    name_rect.left() + crate::primitives::timeline::take::name_width(ui, &name),
                    name_rect.bottom(),
                ),
            );
            let name_response = ui.interact(
                name_hit,
                ui.id().with(("take lane name hit", row.track, row.lane)),
                if enabled {
                    Sense::click()
                } else {
                    Sense::hover()
                },
            );
            name_response.widget_info(|| {
                egui::WidgetInfo::labeled(
                    egui::WidgetType::Button,
                    enabled,
                    format!("Rename {name}"),
                )
            });
            if name_response.double_clicked() {
                self.begin_take_rename(row.track, row.lane, name.clone());
            } else {
                let whole = Rect::from_min_max(
                    egui::pos2(name_hit.right() + 4.0, row.header.top()),
                    egui::pos2(
                        row.header.right() - 30.0,
                        if audio.is_some() {
                            row.header.top() + 18.0
                        } else {
                            row.header.bottom() - TAKE_LANE_SEAM
                        },
                    ),
                );
                let whole_response = ui.interact(
                    whole,
                    ui.id().with(("take lane whole", row.track, row.lane)),
                    if enabled {
                        Sense::click()
                    } else {
                        Sense::hover()
                    },
                );
                whole_response.widget_info(|| {
                    egui::WidgetInfo::labeled(
                        egui::WidgetType::Button,
                        enabled,
                        format!("Use whole take {}", row.lane + 1),
                    )
                });
                if enabled && whole_response.clicked() {
                    self.focused_lane = Some((row.track, row.lane));
                    action = Some(TakeAction::Comp {
                        track: row.track,
                        lane: row.lane,
                        edit: CompEdit::UseWholeTake,
                    });
                }
            }
            let menu_rect = Rect::from_center_size(
                egui::pos2(row.header.right() - 15.0, row.header.center().y),
                egui::vec2(26.0, 24.0),
            );
            let menu_response = crate::primitives::timeline::take::menu_button(
                ui,
                menu_rect,
                ui.id().with(("take lane menu", row.track, row.lane)),
                enabled,
            );
            if menu_response.clicked() {
                self.focused_lane = Some((row.track, row.lane));
            }
            if enabled {
                let keys = &self.keys;
                let item = |ui: &mut Ui, command: Command| {
                    let shortcut = keys.text(ui.ctx(), command);
                    menu::Item::new(command.title())
                        .shortcut(&shortcut)
                        .destructive(command.destructive())
                        .show(ui)
                };
                let is_audio = audio.is_some();
                let picked = menu::show(menu::under(&menu_response), |ui| {
                    if is_audio {
                        // T27 U7: the audio lane menu (no editor for audio takes).
                        let picked = [
                            Command::RenameTake,
                            Command::SoloTake,
                            Command::ResetTakeGain,
                        ]
                        .into_iter()
                        .find(|&command| item(ui, command));
                        menu::separator(ui);
                        let picked = picked.or([Command::UseWholeTake, Command::UnlinkTakes]
                            .into_iter()
                            .find(|&command| item(ui, command)));
                        menu::separator(ui);
                        return picked.or([
                            Command::DeleteTake,
                            Command::FlattenComp,
                            Command::TakeToNewTrack,
                        ]
                        .into_iter()
                        .find(|&command| item(ui, command)));
                    }
                    let picked = [Command::RenameTake, Command::EditTake]
                        .into_iter()
                        .find(|&command| item(ui, command));
                    menu::separator(ui);
                    picked.or([
                        Command::UseWholeTake,
                        Command::DeleteTake,
                        Command::FlattenComp,
                        Command::TakeToNewTrack,
                    ]
                    .into_iter()
                    .find(|&command| item(ui, command)))
                })
                .flatten();
                match picked {
                    Some(Command::RenameTake) => {
                        self.begin_take_rename(row.track, row.lane, name.clone());
                    }
                    Some(Command::EditTake) => {
                        self.focused_lane = Some((row.track, row.lane));
                        action = Some(TakeAction::EditTake {
                            track: row.track,
                            lane: row.lane,
                            clip: self.focused_take_clip,
                        });
                    }
                    Some(
                        command @ (Command::UseWholeTake
                        | Command::DeleteTake
                        | Command::FlattenComp),
                    ) => {
                        action = Some(TakeAction::Comp {
                            track: row.track,
                            lane: row.lane,
                            edit: match command {
                                Command::UseWholeTake => CompEdit::UseWholeTake,
                                Command::DeleteTake => CompEdit::DeleteTake,
                                _ => CompEdit::Flatten,
                            },
                        });
                    }
                    Some(Command::TakeToNewTrack) => {
                        action = Some(TakeAction::TakeToNewTrack {
                            track: row.track,
                            lane: row.lane,
                        });
                    }
                    Some(
                        command @ (Command::SoloTake
                        | Command::ResetTakeGain
                        | Command::UnlinkTakes),
                    ) => {
                        self.focused_lane = Some((row.track, row.lane));
                        action = Some(TakeAction::AudioCommand(command));
                    }
                    _ => {}
                }
            }
        }
        let track_is_audio = track.is_audio();
        let seam = Rect::from_min_max(
            egui::pos2(row.header.left(), row.band.bottom() - TAKE_LANE_SEAM),
            egui::pos2(row.band.right(), row.band.bottom()),
        );
        let seam_response = ui.interact(
            seam,
            ui.id().with(("take lane seam", row.track, row.lane)),
            if enabled {
                Sense::drag()
            } else {
                Sense::hover()
            },
        );
        seam_response.widget_info(|| {
            egui::WidgetInfo::labeled(
                egui::WidgetType::Other,
                enabled,
                format!("Take {} lane height", row.lane + 1),
            )
        });
        if seam_response.hovered() || matches!(self.take_drag, Some(TakeDrag::Height { .. })) {
            ui.ctx().set_cursor_icon(egui::CursorIcon::ResizeVertical);
        }
        if seam_response.drag_started()
            && let Some(pos) = pointer
        {
            self.take_drag = Some(TakeDrag::Height {
                track: row.track,
                lane: row.lane,
                start: track.take_lane_height(row.lane) as f32,
                height: track.take_lane_height(row.lane),
                pointer: pos.y,
            });
        }
        if seam_response.dragged()
            && let Some(TakeDrag::Height {
                track,
                lane,
                start,
                pointer: anchor,
                ..
            }) = self.take_drag
            && let Some(pos) = pointer
        {
            let minimum = if track_is_audio {
                clef_model::project::AUDIO_TAKE_LANE_MIN_HEIGHT
            } else {
                MODEL_MIN_HEIGHT
            };
            let height = quantize_height(start + pos.y - anchor, minimum);
            self.lane_height_preview = Some((track, lane, height));
            self.take_drag = Some(TakeDrag::Height {
                track,
                lane,
                start,
                height,
                pointer: anchor,
            });
        }
        if seam_response.drag_stopped()
            && let Some(TakeDrag::Height {
                track: _track_id,
                lane,
                height,
                ..
            }) = self.take_drag.take()
        {
            self.lane_height_preview = None;
            let mut lanes = track.take_lanes.clone();
            lanes.set_height(lane, height);
            action = Some(TakeAction::View {
                track: row.track,
                lanes,
            });
        }
        action
    }
}

impl ArrangementUi {
    /// T27 U4a: an audio take lane's band: part bands, the take's waveform (full where the comp
    /// plays it), comp cuts; Select drag comps, a cut drag moves a cut, Cmd-drag slips.
    fn audio_band(
        &mut self,
        ui: &mut Ui,
        (viewport, timeline): (&Viewport, &Timeline),
        track: &Track,
        row: TakeLaneRow,
        enabled: bool,
        audio: &AudioLane<'_>,
    ) -> Option<TakeAction> {
        let painter = ui.painter_at(row.band);
        let x = |tick: u64| row.band.left() + viewport.x(tick);
        for &(_, start, end) in &audio.parts {
            let rect = Rect::from_min_max(
                egui::pos2(x(start).max(row.band.left()), row.band.top() + 1.0),
                egui::pos2(x(end).min(row.band.right()), row.band.bottom() - 1.0),
            );
            if rect.is_positive() {
                crate::primitives::timeline::take::body(&painter, rect);
            }
        }
        if !audio.solo && !audio.other_solo {
            for &[start, end] in &audio.active {
                let rect = Rect::from_min_max(
                    egui::pos2(x(start), row.band.top() + 1.0),
                    egui::pos2(x(end), row.band.bottom() - 1.0),
                );
                if rect.is_positive() {
                    crate::primitives::timeline::take::section(&painter, rect);
                }
            }
        }
        let slip = match self.take_drag {
            Some(TakeDrag::Slip {
                part,
                anchor,
                current,
            }) => Some((part, current as i64 - anchor as i64)),
            _ => None,
        };
        for (strip, peaks, rate) in &audio.strips {
            let Some(peaks) = peaks else { continue };
            // While slipping, the take's audio slides inside the fixed bands.
            let shift = slip.map_or(0, |(_, delta)| delta);
            let (start, end) = (
                strip.start.saturating_add_signed(shift),
                strip.end.saturating_add_signed(shift),
            );
            let area = Rect::from_min_max(
                egui::pos2(x(start).max(row.band.left()), row.band.top()),
                egui::pos2(x(end).min(row.band.right()), row.band.bottom()),
            );
            if !area.is_positive() {
                continue;
            }
            let ink = crate::primitives::timeline::take::wave_ink(
                audio.solo || (strip.active && !audio.other_solo),
            );
            viewport.strip_waveform(
                &painter,
                [row.band, area],
                timeline,
                (start, peaks, strip.offset, *rate),
                ink,
                2.0,
            );
        }
        for &(_, _, tick, _, _) in &audio.cuts {
            let at = x(tick);
            if at > row.band.left() && at < row.band.right() {
                crate::primitives::timeline::take::cut(&painter, at, row.band);
            }
        }
        let response = ui.interact(
            row.band,
            ui.id().with(("audio take lane band", row.track, row.lane)),
            if enabled {
                Sense::click_and_drag()
            } else {
                Sense::hover()
            },
        );
        response.widget_info(|| {
            egui::WidgetInfo::labeled(
                egui::WidgetType::Other,
                enabled,
                format!("{} take {} lane", track.name, row.lane + 1),
            )
        });
        let cut_at = |pos: Pos2| {
            audio
                .cuts
                .iter()
                .map(|cut| ((pos.x - x(cut.2)).abs(), *cut))
                .filter(|(distance, _)| *distance <= CUT_TARGET)
                .min_by(|a, b| a.0.total_cmp(&b.0))
                .map(|(_, cut)| cut)
        };
        let part_at = |pos: Pos2| {
            audio
                .parts
                .iter()
                .find(|(_, start, end)| pos.x >= x(*start) && pos.x < x(*end))
                .map(|(id, _, _)| *id)
        };
        let pointer = ui.input(|i| i.pointer.interact_pos());
        let command = ui.input(|i| i.modifiers.command);
        if response.hovered()
            && let Some(pos) = pointer
        {
            if let Some(cut) = cut_at(pos) {
                ui.ctx().set_cursor_icon(egui::CursorIcon::ResizeHorizontal);
                crate::primitives::timeline::take::cut_handle(&painter, x(cut.2), row.band);
            } else if command && part_at(pos).is_some() {
                ui.ctx().set_cursor_icon(egui::CursorIcon::Grab);
            }
        }
        let mut action = None;
        if response.drag_started_by(egui::PointerButton::Primary)
            && enabled
            && let Some(origin) = ui.input(|i| i.pointer.press_origin()).or(pointer)
        {
            self.focused_lane = Some((row.track, row.lane));
            let raw = viewport.tick_at((origin.x - row.band.left()).max(0.0));
            self.take_drag = if let Some((part, cut, tick, lower, upper)) = cut_at(origin) {
                Some(TakeDrag::AudioCut {
                    part,
                    cut,
                    from: tick,
                    current: tick,
                    lower,
                    upper,
                })
            } else if let Some(part) = part_at(origin).filter(|_| command) {
                Some(TakeDrag::Slip {
                    part,
                    anchor: raw,
                    current: raw,
                })
            } else {
                let anchor = snap(self.settings.snap, timeline, raw);
                Some(TakeDrag::Comp {
                    track: row.track,
                    lane: row.lane,
                    anchor,
                    current: anchor,
                })
            };
        }
        if response.dragged_by(egui::PointerButton::Primary)
            && let Some(pos) = pointer
        {
            let raw = viewport.tick_at((pos.x - row.band.left()).max(0.0));
            let free = ui.input(|i| i.modifiers.alt);
            match self.take_drag {
                Some(TakeDrag::Comp {
                    track,
                    lane,
                    anchor,
                    ..
                }) if track == row.track && lane == row.lane => {
                    let current = snap(self.settings.snap, timeline, raw);
                    self.take_drag = Some(TakeDrag::Comp {
                        track,
                        lane,
                        anchor,
                        current,
                    });
                    let (start, end) = (anchor.min(current), anchor.max(current));
                    if start < end {
                        let rect = Rect::from_min_max(
                            egui::pos2(x(start), row.band.top() + 1.0),
                            egui::pos2(x(end), row.band.bottom() - 1.0),
                        );
                        crate::primitives::timeline::take::preview(&painter, rect, false);
                        let at = timeline.position(end);
                        crate::primitives::timeline::take::drag_readout(
                            &painter,
                            pos,
                            &format!("Comp take · {}.{}.{:03}", at.bar, at.beat, at.tick),
                        );
                    }
                }
                Some(TakeDrag::AudioCut {
                    part,
                    cut,
                    from,
                    lower,
                    upper,
                    ..
                }) => {
                    let step = if free {
                        1
                    } else {
                        self.settings.snap.step(timeline, from).max(1)
                    };
                    let mut current = if step == 1 {
                        raw
                    } else {
                        self.settings.snap.nearest(timeline, raw)
                    };
                    let (low, high) = (lower.saturating_add(step), upper.saturating_sub(step));
                    if low <= high {
                        current = current.clamp(low, high);
                    }
                    self.take_drag = Some(TakeDrag::AudioCut {
                        part,
                        cut,
                        from,
                        current,
                        lower,
                        upper,
                    });
                    crate::primitives::timeline::take::cut_handle(&painter, x(current), row.band);
                    let at = timeline.position(current);
                    crate::primitives::timeline::take::drag_readout(
                        &painter,
                        pos,
                        &format!("Cut {}.{}.{:03}", at.bar, at.beat, at.tick),
                    );
                }
                Some(TakeDrag::Slip { part, anchor, .. }) => {
                    let current = if free {
                        raw
                    } else {
                        let delta = snap(self.settings.snap, timeline, raw) as i64
                            - snap(self.settings.snap, timeline, anchor) as i64;
                        anchor.saturating_add_signed(delta)
                    };
                    self.take_drag = Some(TakeDrag::Slip {
                        part,
                        anchor,
                        current,
                    });
                    crate::primitives::timeline::take::slip_anchor(&painter, x(anchor), row.band);
                    let seconds = (timeline.nanos(current.max(anchor))
                        - timeline.nanos(current.min(anchor)))
                        as f64
                        / 1e9;
                    let sign = if current >= anchor { "+" } else { "−" };
                    crate::primitives::timeline::take::drag_readout(
                        &painter,
                        pos,
                        &format!(
                            "Slip {sign}{seconds:.3} s{}",
                            if free { "" } else { " · grid" }
                        ),
                    );
                }
                _ => {}
            }
        }
        if matches!(
            self.take_drag,
            Some(TakeDrag::AudioCut { .. } | TakeDrag::Slip { .. })
        ) && ui.input_mut(|i| i.consume_key(Modifiers::NONE, Key::Escape))
        {
            self.take_drag = None;
        }
        if response.drag_stopped() {
            action = match self.take_drag.take() {
                Some(TakeDrag::Comp {
                    track,
                    lane,
                    anchor,
                    current,
                }) if anchor != current => Some(TakeAction::Comp {
                    track,
                    lane,
                    edit: CompEdit::SelectRange {
                        start: anchor.min(current),
                        end: anchor.max(current),
                    },
                }),
                Some(TakeDrag::AudioCut {
                    part,
                    cut,
                    from,
                    current,
                    ..
                }) if from != current => Some(TakeAction::AudioCut {
                    track: row.track,
                    part,
                    cut,
                    tick: current,
                }),
                Some(TakeDrag::Slip {
                    part,
                    anchor,
                    current,
                }) if anchor != current => Some(TakeAction::AudioSlip {
                    track: row.track,
                    lane: row.lane,
                    part,
                    from: anchor,
                    to: current,
                }),
                other => {
                    self.take_drag = other.filter(|_| false);
                    None
                }
            };
        }
        if response.double_clicked() {
            self.focused_lane = Some((row.track, row.lane));
            action = Some(TakeAction::EditTake {
                track: row.track,
                lane: row.lane,
                clip: None,
            });
        } else if response.clicked() {
            self.focused_lane = Some((row.track, row.lane));
        }
        action
    }

    /// T27 U4: the audio lane header's link glyph, gain chip, S toggle and take gain slider.
    fn audio_lane_header(
        &mut self,
        ui: &mut Ui,
        track: &Track,
        row: TakeLaneRow,
        enabled: bool,
        audio: &AudioLane<'_>,
        name: &str,
    ) -> Option<TakeAction> {
        let painter = ui.painter_at(row.header);
        let name_width = crate::primitives::timeline::take::name_width(ui, name);
        let x = row.header.left() + 8.0 + name_width + 6.0;
        let y = row.header.top() + 13.0;
        if audio.linked > 1 {
            crate::primitives::timeline::take::linked(&painter, egui::pos2(x, y), audio.linked);
            crate::primitives::timeline::take::hint(
                ui,
                Rect::from_min_size(egui::pos2(x, y - 7.0), egui::vec2(22.0, 14.0)),
                ui.id().with(("take link", row.track, row.lane)),
                &format!(
                    "Linked with {} tracks — comp edits apply to all",
                    audio.linked - 1
                ),
            );
        }
        let mut action = None;
        // The second row: a lane is at least AUDIO_TAKE_LANE_MIN_HEIGHT, so it always fits
        // above the seam.
        let controls = Rect::from_min_max(
            egui::pos2(row.header.left() + 8.0, row.header.top() + 20.0),
            egui::pos2(row.header.right() - 8.0, row.header.top() + 44.0),
        );
        ui.scope_builder(
            egui::UiBuilder::new()
                .max_rect(controls)
                .layout(egui::Layout::left_to_right(egui::Align::Center)),
            |ui| {
                ui.spacing_mut().item_spacing = egui::vec2(6.0, 0.0);
                let solo = crate::primitives::mute_solo::lamp(
                    ui,
                    "S",
                    "Solo take — listen to this take alone; the comp is unchanged",
                    true,
                    audio.solo,
                    enabled,
                );
                if solo.clicked() {
                    action = Some(TakeAction::AudioSolo {
                        track: row.track,
                        lane: row.lane,
                    });
                }
                {
                    let mut value = self
                        .gain_edit
                        .filter(|(t, l, _)| *t == row.track && *l == row.lane)
                        .map_or(f32::from(audio.gain) / 10.0, |(_, _, db)| db);
                    let label = format!("{} take {} gain", track.name, row.lane + 1);
                    let response = crate::primitives::value_slider::ValueSlider::new(
                        &label,
                        &mut value,
                        -30.0..=12.0,
                    )
                    .step(0.1, 1.0)
                    .default_value(0.0)
                    .unit("dB")
                    .width(96.0)
                    .track()
                    .enabled(enabled)
                    .show(ui);
                    // U4: the 0 dB mark on the travel, and the value beside it.
                    crate::primitives::timeline::take::zero_mark(ui.painter(), response.rect);
                    crate::primitives::text::value(ui, &format!("{value:.1} dB"), value != 0.0);
                    let reset = response.double_clicked();
                    if reset {
                        value = 0.0;
                    }
                    if response.dragged() {
                        self.gain_edit = Some((row.track, row.lane, value));
                    } else if response.drag_stopped() || response.changed() || reset {
                        self.gain_edit = None;
                        let gain = (value * 10.0).round() as i16;
                        if gain != audio.gain {
                            action = Some(TakeAction::AudioGain {
                                track: row.track,
                                lane: row.lane,
                                gain,
                            });
                        }
                    }
                }
            },
        );
        action
    }
}

pub(super) fn take_note_rects(
    clip: &Clip,
    lane: usize,
    band: Rect,
    viewport: &Viewport,
) -> Vec<(Rect, bool)> {
    let Some(take) = clip.takes.get(lane) else {
        return Vec::new();
    };
    let mut notes = Vec::new();
    for event in &take.events {
        let Message::Note { key, end, .. } = event.message else {
            continue;
        };
        if event.tick >= clip.end || end <= clip.start {
            continue;
        }
        let active = clip.sections.iter().any(|section| {
            section.take == take.id && section.start <= event.tick && event.tick < section.end
        });
        notes.push((event.tick.max(clip.start), end.min(clip.end), key, active));
    }
    if notes.is_empty() {
        return Vec::new();
    }
    let use_active = notes.iter().any(|note| note.3);
    let (low, high) = notes
        .iter()
        .filter(|note| !use_active || note.3)
        .fold((127_u8, 0_u8), |(low, high), note| {
            (low.min(note.2), high.max(note.2))
        });
    let midpoint = (f32::from(low) + f32::from(high)) * 0.5;
    let half = ((f32::from(high) - f32::from(low)) * 0.5 + 1.0).max(6.0);
    let [pitch_low, pitch_high] = [midpoint - half, midpoint + half];
    let top = band.top() + 4.0;
    let bottom = band.bottom() - 4.0;
    let mut rects = Vec::new();
    for (start, end, key, active) in notes {
        let left = (band.left() + viewport.x(start)).clamp(band.left(), band.right());
        let right = (band.left() + viewport.x(end)).clamp(band.left(), band.right());
        if right <= left {
            continue;
        }
        let position = (f32::from(key) - pitch_low) / (pitch_high - pitch_low);
        let y = (bottom - position * (bottom - top)).clamp(top, bottom - 2.0);
        rects.push((
            Rect::from_min_max(egui::pos2(left, y), egui::pos2(right, y + 2.0)),
            active,
        ));
    }
    rects
}

fn snap(snap: Snap, timeline: &Timeline, tick: u64) -> u64 {
    if snap == Snap::Off {
        tick
    } else {
        snap.nearest(timeline, tick)
    }
}

fn quantize_height(height: f32, minimum: u16) -> u16 {
    let step = TAKE_LANE_HEIGHT_STEP;
    let clamped = height.clamp(minimum as f32, MODEL_MAX_HEIGHT as f32);
    (clamped / step).round() as u16 * step as u16
}

fn plays_summary(timeline: &Timeline, ranges: &[[u64; 2]]) -> String {
    match ranges {
        [] => "Not in comp".into(),
        [range] => {
            let start = timeline.position(range[0]);
            let end = timeline.position(range[1]);
            format!(
                "Plays {}.{}–{}.{}",
                start.bar, start.beat, end.bar, end.beat
            )
        }
        ranges => format!("Plays {} ranges", ranges.len()),
    }
}

#[derive(Clone, Copy)]
struct Cut {
    section: usize,
    clip: ClipId,
    tick: u64,
    x: f32,
}

fn cut_at(
    _timeline: &Timeline,
    clips: &[Clip],
    _track: u64,
    lane: usize,
    band: Rect,
    viewport: &Viewport,
    pos: Pos2,
) -> Option<Cut> {
    let mut best: Option<(f32, usize, ClipId, u64)> = None;
    for clip in clips {
        if lane >= clip.takes.len() {
            continue;
        }
        let take = clip.takes[lane].id;
        for (section, pair) in clip.sections.windows(2).enumerate() {
            if pair[0].take != take && pair[1].take != take {
                continue;
            }
            let x = band.left() + viewport.x(pair[1].start);
            let distance = (pos.x - x).abs();
            if distance <= CUT_TARGET && best.is_none_or(|(closest, _, _, _)| distance < closest) {
                best = Some((distance, section + 1, clip.id(), pair[1].start));
            }
        }
    }
    best.map(|(_, section, clip, tick)| Cut {
        section,
        clip,
        tick,
        x: band.left() + viewport.x(tick),
    })
}

impl App {
    pub(crate) fn apply_take_action(&mut self, action: TakeAction) {
        let track = match &action {
            TakeAction::Comp { track, .. }
            | TakeAction::TakeToNewTrack { track, .. }
            | TakeAction::View { track, .. }
            | TakeAction::EditTake { track, .. }
            | TakeAction::AudioCut { track, .. }
            | TakeAction::AudioSlip { track, .. }
            | TakeAction::AudioGain { track, .. }
            | TakeAction::AudioSolo { track, .. } => *track,
            TakeAction::AudioCommand(command) => {
                if self.audio_command_enabled(*command) {
                    self.dispatch_audio_command(*command);
                }
                return;
            }
        };
        if self.view.selected != Some(track) {
            self.select_track(track);
        }
        // T27: take actions on an audio track become audio part edits.
        if self
            .view
            .project
            .tracks
            .iter()
            .any(|t| t.id == track && t.is_audio())
        {
            self.audio_take_action(action);
            return;
        }
        match action {
            TakeAction::Comp { track, lane, edit } => {
                self.send(Action::CompEdit {
                    expected: self.view.project.midi.clone(),
                    track,
                    lane,
                    edit,
                });
            }
            TakeAction::TakeToNewTrack { track, lane } => {
                self.send(Action::TakeToNewTrack {
                    expected: self.view.project.midi.clone(),
                    track,
                    lane,
                });
            }
            TakeAction::View { track, lanes } => {
                self.send(Action::TrackView { track, lanes });
            }
            TakeAction::EditTake { track, lane, clip } => {
                let arrangement = &self.view.project.midi;
                let ids: Vec<(ClipId, u64)> = match clip {
                    Some(clip) => arrangement
                        .find_clip(clip)
                        .filter(|(owner, clip)| *owner == track && lane < clip.takes.len())
                        .map(|(_, clip)| vec![(clip.id(), clip.takes[lane].id)])
                        .unwrap_or_default(),
                    None => arrangement
                        .clips(track)
                        .iter()
                        .filter(|clip| lane < clip.takes.len())
                        .map(|clip| (clip.id(), clip.takes[lane].id))
                        .collect(),
                };
                if ids.is_empty() {
                    return;
                }
                let start = arrangement
                    .find_clip(ids[0].0)
                    .map_or(0, |(_, clip)| clip.start);
                self.arrangement_ui.selected = ids.iter().map(|(id, _)| *id).collect();
                self.piano_roll.open_take_lane(&ids, lane);
                self.piano_roll.reveal(start);
                self.piano_roll_open = true;
                self.select_track(track);
            }
            _ => {}
        }
    }

    /// T27: carry out a take lane action on an audio track.
    fn audio_take_action(&mut self, action: TakeAction) {
        use clef_model::audio::{Grid, PartEdit};
        let Some(grid) = self.part_grid() else {
            return;
        };
        let edit = |edit| Some(Action::EditAudioParts(edit));
        let action = match action {
            TakeAction::Comp {
                track,
                lane,
                edit: comp,
            } => match comp {
                CompEdit::SelectRange { start, end } => edit(PartEdit::Comp {
                    track,
                    range: [grid.frame(start), grid.frame(end)],
                    take: lane,
                }),
                CompEdit::UseWholeTake => edit(PartEdit::UseWholeTake { track, take: lane }),
                CompEdit::DeleteTake => edit(PartEdit::DeleteTake { track, take: lane }),
                CompEdit::Flatten => edit(PartEdit::Flatten { track }),
                _ => None,
            },
            TakeAction::TakeToNewTrack { track, lane } => {
                Some(Action::AudioTakeToNewTrack { track, take: lane })
            }
            TakeAction::View { track, lanes } => Some(Action::TrackView { track, lanes }),
            TakeAction::EditTake { .. } => {
                self.view.message = "Audio takes have no editor yet.".into();
                None
            }
            TakeAction::AudioCut {
                part, cut, tick, ..
            } => edit(PartEdit::MoveCut {
                part,
                cut,
                frame: grid.frame(tick),
            }),
            TakeAction::AudioSlip {
                lane,
                part,
                from,
                to,
                ..
            } => edit(PartEdit::Slip {
                part,
                take: lane,
                frames: grid.frame(to) as i64 - grid.frame(from) as i64,
            }),
            TakeAction::AudioGain { track, lane, gain } => edit(PartEdit::TakeGain {
                track,
                take: lane,
                gain,
            }),
            TakeAction::AudioSolo { track, lane } => Some(Action::SoloTake {
                track,
                take: (self.view.solo_takes.get(&track) != Some(&lane)).then_some(lane),
            }),
            TakeAction::AudioCommand(_) => None,
        };
        if let Some(action) = action {
            self.send(action);
        }
    }
}
