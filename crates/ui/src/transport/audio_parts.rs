use super::*;

/// T14: draw the parts of audio track `track` in its lane (D05, D106).
pub(super) fn draw_audio_parts(
    (waveforms, parts_ui): (
        &mut crate::waveforms::Waveforms,
        &mut crate::audio_parts::AudioPartsUi,
    ),
    view: &clef_session::Snapshot,
    ui: &egui::Ui,
    (viewport, snap): (
        &crate::primitives::timeline::Viewport,
        clef_model::midi::Snap,
    ),
    [left, top, right, bottom]: [f32; 4],
    track: &clef_model::project::Track,
    (colour, keys, tool, edit_enabled): (
        egui::Color32,
        &crate::commands::Keymap,
        crate::edit_tools::EditTool,
        bool,
    ),
) -> Option<crate::audio_parts::Request> {
    {
        use crate::primitives::timeline::{AudioPartState, AudioPartView};
        let rect = egui::Rect::from_min_max(egui::pos2(left, top), egui::pos2(right, bottom));
        let timeline = &view.project.timeline;
        let parts = view.project.audio_parts.clone();
        let package = view.media_package();
        let rate_label = |rate: u32| {
            let khz = f64::from(rate) / 1000.0;
            if khz.fract() == 0.0 {
                format!("{khz:.0} kHz")
            } else {
                format!("{khz:.1} kHz")
            }
        };
        let rates: Vec<(u64, String)> = view
            .unavailable_media
            .iter()
            .filter_map(|id| Some((*id, rate_label(parts.media(*id)?.rate))))
            .collect();
        let grid = clef_session::PartGrid::new(timeline, view.rate).ok()?;
        let tick = |frame: u64| crate::audio_takes::tick_of(&grid, frame);
        // T27: the pointer edits hit-test the parts as they are; the lane draws the edit a
        // fade, shape or cut-crossfade drag will make on release.
        let original = parts.clone();
        let parts = parts_ui
            .preview(track.id)
            .and_then(|edit| {
                let audio: std::collections::HashSet<u64> = view
                    .project
                    .tracks
                    .iter()
                    .filter(|t| t.is_audio())
                    .map(|t| t.id)
                    .collect();
                let mut preview = (*parts).clone();
                let mut next = view.project.next_id;
                preview
                    .apply(edit, &grid, &audio, &mut next)
                    .ok()
                    .map(|()| std::sync::Arc::new(preview))
            })
            .unwrap_or(parts);
        let list = parts.parts(track.id);
        let edges = clef_model::audio::play::edges(list, &grid);
        let entries: Vec<_> = list
            .iter()
            .zip(&edges)
            .filter_map(|(part, edges)| parts.media(part.media).map(|media| (part, media, edges)))
            .collect();
        let peaks_of = |waveforms: &mut crate::waveforms::Waveforms, id: u64| {
            let media = parts.media(id)?;
            (!view.missing_media.contains(&id))
                .then(|| waveforms.get(ui.ctx(), package.as_deref(), media.id, &media.file))
                .flatten()
        };
        let peaks: Vec<_> = entries
            .iter()
            .map(|(_, media, _)| peaks_of(waveforms, media.id))
            .collect();
        let solo = view.solo_takes.get(&track.id).copied();
        // T27: a part with takes draws its comp (or its soloed take) strip by strip.
        let comp_strips: Vec<
            Vec<(
                crate::audio_takes::Strip,
                Option<std::sync::Arc<clef_session::Peaks>>,
            )>,
        > = entries
            .iter()
            .map(|(part, _, _)| {
                let strips = match solo {
                    Some(take) if part.takes.is_some() => {
                        crate::audio_takes::lane_strips(part, take, &grid, true)
                    }
                    _ => crate::audio_takes::row_strips(&parts, track.id, part, &grid),
                };
                strips
                    .into_iter()
                    .map(|strip| (strip, peaks_of(waveforms, strip.media)))
                    .collect()
            })
            .collect();
        let cut_spans: Vec<Vec<clef_model::audio::play::CutSpan>> = entries
            .iter()
            .map(|(part, _, _)| {
                clef_model::audio::play::cut_spans(part, &grid, parts.comp_crossfade)
            })
            .collect();
        let views: Vec<AudioPartView<'_>> = entries
            .iter()
            .zip(&peaks)
            .zip(comp_strips.iter().zip(&cut_spans))
            .map(|(((part, media, edges), peaks), (strips, cuts))| {
                let state = if view.missing_media.contains(&media.id) {
                    AudioPartState::Missing
                } else if let Some((_, rate)) = rates.iter().find(|(id, _)| *id == media.id) {
                    AudioPartState::Unavailable(rate)
                } else {
                    AudioPartState::Waveform {
                        peaks: peaks.as_deref(),
                        offset: part.offset,
                        rate: media.rate,
                    }
                };
                let start = part.start_frame(&grid);
                let end = start + part.frames;
                let mut view_part = AudioPartView::plain(
                    part.id,
                    [part.start, tick(end).max(part.start + 1)],
                    if part.name.is_empty() {
                        media.file.strip_suffix(".wav").unwrap_or(&media.file)
                    } else {
                        &part.name
                    },
                    state,
                    part.muted,
                    parts_ui.selected.contains(&part.id),
                );
                view_part.strips = strips
                    .iter()
                    .map(|(strip, peaks)| crate::primitives::timeline::StripView {
                        start: strip.start,
                        end: strip.end,
                        peaks: peaks.as_deref(),
                        offset: strip.offset,
                        rate: media.rate,
                        active: strip.active,
                    })
                    .collect();
                view_part.cross_in = edges
                    .cross_in
                    .map(|(frames, curve)| (tick(start + frames), curve));
                view_part.cross_out = edges
                    .cross_out
                    .map(|(frames, curve)| (tick(end - frames), curve));
                if !edges.crossed[0] && edges.fade_in.0 > 0 {
                    view_part.fade_in = Some((tick(start + edges.fade_in.0), edges.fade_in.1));
                }
                if !edges.crossed[1] && edges.fade_out.0 > 0 {
                    view_part.fade_out = Some((tick(end - edges.fade_out.0), edges.fade_out.1));
                }
                view_part.crossed = edges.crossed;
                view_part.cuts = cuts
                    .iter()
                    .map(|cut| (tick(cut.start), tick(cut.end), cut.shape.curve()))
                    .collect();
                view_part.takes = part.take_count();
                view_part.solo = solo.filter(|_| part.takes.is_some());
                view_part
            })
            .collect();
        viewport.audio_parts(ui, rect, timeline, (&track.name, colour), &views);
        let list = original.parts(track.id);
        let geometry: Vec<crate::audio_parts::Geometry> = list
            .iter()
            .zip(clef_model::audio::play::edges(list, &grid))
            .filter_map(|(part, edges)| {
                let media = original.media(part.media)?;
                let start = part.start_frame(&grid);
                Some(crate::audio_parts::Geometry {
                    id: part.id,
                    start: part.start,
                    end: tick(start + part.frames).max(part.start + 1),
                    muted: part.muted,
                    missing: view.missing_media.contains(&media.id),
                    unavailable: view.unavailable_media.contains(&media.id),
                    frames: [start, start + part.frames],
                    fades: [edges.fade_in, edges.fade_out],
                    crossed: edges.crossed,
                    cuts: clef_model::audio::play::cut_spans(part, &grid, original.comp_crossfade),
                    takes: part.take_count(),
                    linked: part.group().is_some(),
                })
            })
            .collect();
        if tool != crate::edit_tools::EditTool::Pointer {
            return parts_ui.tool_lane(ui, viewport, rect, track.id, &geometry, edit_enabled);
        }
        parts_ui.lane(
            ui,
            (viewport, &grid),
            timeline,
            snap,
            rect,
            (track.id, &track.name),
            &geometry,
            (view.transport.audible_tick, keys),
        )
    }
}
