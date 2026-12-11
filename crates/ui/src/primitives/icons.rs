//! Icons (T18 Phase 3): the one vector glyph set every glyph-only control draws. Glyphs carry no
//! tile, border or label; the host gives the colour (foundations, lamps and state colour).
use crate::theme;
use eframe::egui::{self, Color32, Painter, Pos2, Shape, Stroke, vec2};

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum Icon {
    Start,
    Play,
    Stop,
    Record,
    Loop,
    Metronome,
    /// Fit the content to the visible width: arrows out to two bounds.
    FitWidth,
    /// Fit the content to the visible height.
    FitHeight,
    /// A magnifier: the search field's leading glyph.
    Search,
    /// A cross: clear a field, close a panel.
    Close,
    /// A tick: the checkbox mark.
    Check,
    /// A bracket over a 3 (D102).
    Triplet,
    /// A note head with its dot (D102).
    Dotted,
    /// A plus: create (T41 create-tracks glyph, drawn in `CREATE`).
    Plus,
    /// A window with its left pane: show or hide the left drawer (T41).
    Drawer,
    /// A window with an arrow leaving it: detach a panel into its own window (T41 S2).
    Detach,
    /// An arrow entering a window: attach a detached panel again (T41 S2).
    Attach,
    /// A frame with its top half raised: half or full height panel (T41 S2).
    PanelFull,
    /// A keyboard octave: the editor's empty-state glyph (T41 S9).
    Keys,
    /// Three faders: the mixer's empty-state glyph (T41 S9).
    Faders,
    /// Stacked track lanes: the arrangement's empty-state glyph (T41 S9).
    Lanes,
    /// A triangle with its mark (D88): a missing or unavailable item, drawn in `danger`.
    Warning,
    /// A speaker crossed out (D106): after a muted part's name.
    Muted,
    /// A bracket pair around a dot (T14 U4): punch recording.
    Punch,
    /// Two stacked parts (D106): the "N muted below" badge.
    Layers,
    /// Two chain links (T27 U4): a take lane linked with other tracks in a take group.
    Link,
    /// A fader path with the send branching above the cap (T50): a pre-fader send.
    SendPre,
    /// The send branching below the cap (T50): a post-fader send.
    SendPost,
    /// Three dots in a column (T50): a row's menu.
    More,
    Pointer,
    Pencil,
    Spray,
    Eraser,
    Glue,
    Sine,
    SquareWave,
    TriangleWave,
    SawUp,
    SawDown,
    FollowPlayhead,
}

impl Icon {
    /// Every glyph, in gallery order.
    pub const ALL: [Self; 40] = [
        Self::Start,
        Self::Play,
        Self::Stop,
        Self::Record,
        Self::Loop,
        Self::Metronome,
        Self::FitWidth,
        Self::FitHeight,
        Self::Search,
        Self::Close,
        Self::Check,
        Self::Triplet,
        Self::Dotted,
        Self::Plus,
        Self::Drawer,
        Self::Detach,
        Self::Attach,
        Self::PanelFull,
        Self::Keys,
        Self::Faders,
        Self::Lanes,
        Self::Warning,
        Self::Muted,
        Self::Punch,
        Self::Layers,
        Self::Link,
        Self::SendPre,
        Self::SendPost,
        Self::More,
        Self::Pointer,
        Self::Pencil,
        Self::Spray,
        Self::Eraser,
        Self::Glue,
        Self::Sine,
        Self::SquareWave,
        Self::TriangleWave,
        Self::SawUp,
        Self::SawDown,
        Self::FollowPlayhead,
    ];
}

impl Icon {
    /// Strokes the glyph centred on `center` in a `size`-point square.
    pub fn paint(self, painter: &Painter, center: Pos2, size: f32, color: Color32) {
        let point = |x, y| center + vec2(x, y) * (size / 2.0);
        let stroke = Stroke::new(theme::TOOL_STROKE, color);
        let line = |points: &[(f32, f32)]| {
            painter.add(Shape::line(
                points.iter().map(|&(x, y)| point(x, y)).collect(),
                stroke,
            ));
        };
        let polygon = |points: &[(f32, f32)], fill, edge| {
            painter.add(Shape::convex_polygon(
                points.iter().map(|&(x, y)| point(x, y)).collect(),
                fill,
                edge,
            ));
        };
        match self {
            Self::Pointer => line(&[
                (-0.55, -0.85),
                (0.65, 0.18),
                (0.11, 0.22),
                (0.35, 0.70),
                (0.08, 0.84),
                (-0.18, 0.34),
                (-0.54, 0.68),
                (-0.55, -0.85),
            ]),
            Self::FollowPlayhead => {
                line(&[(0.0, -0.75), (0.0, 0.75)]);
                line(&[(-0.88, 0.0), (-0.28, 0.0), (-0.55, -0.26)]);
                line(&[(-0.28, 0.0), (-0.55, 0.26)]);
                line(&[(0.38, -0.45), (0.82, -0.45)]);
                line(&[(0.38, 0.45), (0.82, 0.45)]);
            }
            Self::Pencil => {
                line(&[
                    (-0.74, 0.74),
                    (-0.57, 0.18),
                    (0.42, -0.81),
                    (0.81, -0.42),
                    (-0.18, 0.57),
                    (-0.74, 0.74),
                ]);
                line(&[(0.20, -0.59), (0.59, -0.20)]);
            }
            Self::Spray => {
                line(&[
                    (-0.76, 0.74),
                    (-0.76, -0.23),
                    (0.10, -0.23),
                    (0.10, 0.74),
                    (-0.76, 0.74),
                ]);
                line(&[
                    (-0.62, -0.23),
                    (-0.62, -0.56),
                    (-0.06, -0.56),
                    (-0.06, -0.23),
                ]);
                for (x, y) in [(0.23, -0.56), (0.59, -0.72), (0.67, -0.42), (0.85, -0.61)] {
                    painter.circle_filled(point(x, y), size * 0.055, color);
                }
            }
            Self::Eraser => {
                line(&[
                    (-0.81, 0.18),
                    (0.15, -0.78),
                    (0.77, -0.16),
                    (-0.05, 0.66),
                    (-0.33, 0.66),
                    (-0.81, 0.18),
                ]);
                line(&[(-0.48, -0.15), (0.13, 0.46)]);
                line(&[(-0.05, 0.66), (0.77, 0.66)]);
            }
            Self::Glue => {
                line(&[
                    (-0.45, 0.78),
                    (-0.45, -0.31),
                    (-0.22, -0.52),
                    (-0.10, -0.82),
                    (0.10, -0.82),
                    (0.22, -0.52),
                    (0.45, -0.31),
                    (0.45, 0.78),
                    (-0.45, 0.78),
                ]);
                line(&[(-0.44, 0.12), (0.44, 0.12)]);
                line(&[(-0.22, -0.52), (0.22, -0.52)]);
            }
            Self::Sine => line(&[
                (-0.9, 0.0),
                (-0.73, -0.46),
                (-0.55, -0.63),
                (-0.36, -0.44),
                (-0.17, 0.0),
                (0.02, 0.44),
                (0.20, 0.63),
                (0.39, 0.46),
                (0.56, 0.0),
            ]),
            Self::SquareWave => line(&[
                (-0.88, 0.54),
                (-0.64, 0.54),
                (-0.64, -0.54),
                (-0.11, -0.54),
                (-0.11, 0.54),
                (0.41, 0.54),
                (0.41, -0.54),
                (0.63, -0.54),
            ]),
            Self::TriangleWave => line(&[
                (-0.90, 0.54),
                (-0.50, -0.58),
                (-0.11, 0.54),
                (0.27, -0.58),
                (0.63, 0.54),
            ]),
            Self::SawUp => line(&[(-0.88, 0.54), (-0.13, -0.58), (-0.13, 0.54), (0.63, -0.58)]),
            Self::SawDown => line(&[(-0.88, -0.58), (-0.13, 0.54), (-0.13, -0.58), (0.63, 0.54)]),
            Self::Start => {
                line(&[(-0.8, -0.7), (-0.8, 0.7)]);
                polygon(
                    &[(-0.55, 0.0), (0.65, -0.75), (0.65, 0.75)],
                    color,
                    Stroke::NONE,
                );
            }
            Self::Play => {
                polygon(
                    &[(-0.55, -0.8), (0.8, 0.0), (-0.55, 0.8)],
                    color,
                    Stroke::NONE,
                );
            }
            Self::Stop => {
                painter.rect_filled(
                    egui::Rect::from_two_pos(point(-0.65, -0.65), point(0.65, 0.65)),
                    0.0,
                    color,
                );
            }
            Self::Record => {
                painter.circle_filled(center, size * 0.4, color);
            }
            Self::Loop => {
                line(&[(-0.84, -0.02), (-0.84, -0.5), (0.82, -0.5)]);
                line(&[(0.43, -0.89), (0.82, -0.5), (0.43, -0.11)]);
                line(&[(0.84, 0.02), (0.84, 0.5), (-0.82, 0.5)]);
                line(&[(-0.43, 0.89), (-0.82, 0.5), (-0.43, 0.11)]);
            }
            Self::FitWidth => {
                line(&[(-0.85, -0.7), (-0.85, 0.7)]);
                line(&[(0.85, -0.7), (0.85, 0.7)]);
                line(&[(-0.55, 0.0), (0.55, 0.0)]);
                line(&[(-0.3, -0.25), (-0.55, 0.0), (-0.3, 0.25)]);
                line(&[(0.3, -0.25), (0.55, 0.0), (0.3, 0.25)]);
            }
            Self::FitHeight => {
                line(&[(-0.7, -0.85), (0.7, -0.85)]);
                line(&[(-0.7, 0.85), (0.7, 0.85)]);
                line(&[(0.0, -0.55), (0.0, 0.55)]);
                line(&[(-0.25, -0.3), (0.0, -0.55), (0.25, -0.3)]);
                line(&[(-0.25, 0.3), (0.0, 0.55), (0.25, 0.3)]);
            }
            Self::Metronome => {
                polygon(
                    &[(-0.72, 0.78), (-0.25, -0.72), (0.25, -0.72), (0.72, 0.78)],
                    Color32::TRANSPARENT,
                    stroke,
                );
                line(&[(-0.04, 0.43), (0.74, -0.49)]);
            }
            Self::Search => {
                painter.circle_stroke(point(-0.18, -0.18), size * 0.3, stroke);
                line(&[(0.27, 0.27), (0.8, 0.8)]);
            }
            Self::Close => {
                line(&[(-0.6, -0.6), (0.6, 0.6)]);
                line(&[(0.6, -0.6), (-0.6, 0.6)]);
            }
            Self::Check => {
                line(&[(-0.7, 0.0), (-0.2, 0.55), (0.75, -0.6)]);
            }
            Self::Triplet => {
                line(&[(-0.85, -0.2), (-0.85, -0.6), (0.85, -0.6), (0.85, -0.2)]);
                painter.text(
                    point(0.0, 0.3),
                    egui::Align2::CENTER_CENTER,
                    "3",
                    crate::theme::text::font(size * 0.75),
                    color,
                );
            }
            Self::Dotted => {
                painter.circle_filled(point(-0.3, 0.45), size * 0.2, color);
                line(&[(-0.1, 0.45), (-0.1, -0.85)]);
                painter.circle_filled(point(0.55, 0.45), size * 0.09, color);
            }
            Self::Plus => {
                line(&[(0.0, -0.8), (0.0, 0.8)]);
                line(&[(-0.8, 0.0), (0.8, 0.0)]);
            }
            Self::Drawer => {
                polygon(
                    &[(-0.85, -0.7), (0.85, -0.7), (0.85, 0.7), (-0.85, 0.7)],
                    Color32::TRANSPARENT,
                    stroke,
                );
                line(&[(-0.3, -0.7), (-0.3, 0.7)]);
            }
            Self::Detach => {
                line(&[
                    (-0.1, -0.55),
                    (-0.85, -0.55),
                    (-0.85, 0.85),
                    (0.55, 0.85),
                    (0.55, 0.1),
                ]);
                line(&[(-0.2, 0.2), (0.85, -0.85)]);
                line(&[(0.25, -0.85), (0.85, -0.85), (0.85, -0.25)]);
            }
            Self::Attach => {
                line(&[
                    (-0.1, -0.55),
                    (-0.85, -0.55),
                    (-0.85, 0.85),
                    (0.55, 0.85),
                    (0.55, 0.1),
                ]);
                line(&[(0.85, -0.85), (-0.2, 0.2)]);
                line(&[(-0.2, -0.4), (-0.2, 0.2), (0.4, 0.2)]);
            }
            Self::PanelFull => {
                polygon(
                    &[(-0.85, -0.75), (0.85, -0.75), (0.85, 0.75), (-0.85, 0.75)],
                    Color32::TRANSPARENT,
                    stroke,
                );
                line(&[(-0.85, 0.15), (0.85, 0.15)]);
                line(&[(-0.3, -0.15), (0.0, -0.45), (0.3, -0.15)]);
            }
            Self::Keys => {
                polygon(
                    &[(-0.9, -0.7), (0.9, -0.7), (0.9, 0.7), (-0.9, 0.7)],
                    Color32::TRANSPARENT,
                    stroke,
                );
                for x in [-0.45, 0.0, 0.45] {
                    line(&[(x, 0.05), (x, 0.7)]);
                }
                for x in [-0.45, 0.0, 0.45] {
                    painter.rect_filled(
                        egui::Rect::from_two_pos(point(x - 0.12, -0.7), point(x + 0.12, 0.05)),
                        0.0,
                        color,
                    );
                }
            }
            Self::Faders => {
                for (x, y) in [(-0.6, 0.25), (0.0, -0.35), (0.6, 0.45)] {
                    line(&[(x, -0.85), (x, 0.85)]);
                    painter.rect_filled(
                        egui::Rect::from_two_pos(point(x - 0.2, y - 0.1), point(x + 0.2, y + 0.1)),
                        0.0,
                        color,
                    );
                }
            }
            Self::Lanes => {
                for y in [-0.6, 0.0, 0.6] {
                    painter.rect_stroke(
                        egui::Rect::from_two_pos(point(-0.85, y - 0.2), point(0.85, y + 0.2)),
                        size * 0.04,
                        stroke,
                        egui::StrokeKind::Middle,
                    );
                }
                for y in [-0.6, 0.0, 0.6] {
                    line(&[(-0.5, y - 0.2), (-0.5, y + 0.2)]);
                }
            }
            Self::Warning => {
                line(&[(0.0, -0.8), (0.85, 0.7), (-0.85, 0.7), (0.0, -0.8)]);
                line(&[(0.0, -0.25), (0.0, 0.2)]);
                painter.circle_filled(point(0.0, 0.45), size * 0.05, color);
            }
            Self::Layers => {
                for (x, y) in [(-0.25, -0.25), (0.15, 0.15)] {
                    painter.rect_stroke(
                        egui::Rect::from_two_pos(
                            point(x - 0.55, y - 0.4),
                            point(x + 0.55, y + 0.4),
                        ),
                        size * 0.05,
                        stroke,
                        egui::StrokeKind::Middle,
                    );
                }
            }
            // The fader path runs top to bottom with the cap as a bar across it; the send
            // branches to the right above the cap (pre) or below it (post).
            Self::SendPre | Self::SendPost => {
                line(&[(-0.4, -0.9), (-0.4, 0.9)]);
                line(&[(-0.8, 0.0), (0.0, 0.0)]);
                let y = if self == Self::SendPre { -0.55 } else { 0.55 };
                line(&[(-0.4, y), (0.8, y)]);
                line(&[(0.45, y - 0.3), (0.8, y), (0.45, y + 0.3)]);
            }
            Self::More => {
                for y in [-0.6, 0.0, 0.6] {
                    painter.circle_filled(point(0.0, y), size * 0.08, color);
                }
            }
            Self::Link => {
                for (x, y) in [(-0.3, 0.3), (0.3, -0.3)] {
                    painter.rect_stroke(
                        egui::Rect::from_center_size(point(x, y), vec2(0.95, 0.5) * (size / 2.0))
                            .rotate_bb(egui::emath::Rot2::from_angle(-0.785)),
                        size * 0.12,
                        stroke,
                        egui::StrokeKind::Middle,
                    );
                }
            }
            Self::Punch => {
                line(&[(-0.35, -0.75), (-0.75, -0.75), (-0.75, 0.75), (-0.35, 0.75)]);
                line(&[(0.35, -0.75), (0.75, -0.75), (0.75, 0.75), (0.35, 0.75)]);
                painter.circle_filled(point(0.0, 0.0), size * 0.14, color);
            }
            Self::Muted => {
                // Box and cone as two convex shapes.
                polygon(
                    &[(-0.8, -0.3), (-0.4, -0.3), (-0.4, 0.3), (-0.8, 0.3)],
                    color,
                    Stroke::NONE,
                );
                polygon(
                    &[(-0.4, -0.3), (0.05, -0.7), (0.05, 0.7), (-0.4, 0.3)],
                    color,
                    Stroke::NONE,
                );
                line(&[(0.3, -0.3), (0.85, 0.3)]);
                line(&[(0.85, -0.3), (0.3, 0.3)]);
            }
        }
    }
}
