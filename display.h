#pragma once
#include <opxy/draw.hpp>
#include "voice_types.h"
namespace troupe {
// SDK drawing frame: mutable outlines, points, nodes, text slots, palette entries.
// Five figures are a window onto a ring of ten characters in Voice order: the
// selected voice stands in the centre, flanked by its four Cast companions.
const unsigned display_singers=5;
// Authored outlines keep five matching mouths within the four-path SDK limit.
const unsigned mouth_steps=17;
const unsigned body_node=display_singers*mouth_steps;
const unsigned open_eyes_node=body_node+display_singers*voice_count;
const unsigned closed_eyes_node=open_eyes_node+display_singers;
const unsigned projection_node=closed_eyes_node+display_singers;
const unsigned background_node=projection_node+display_singers;
const unsigned face_node=background_node+1;
// Each figure's spotlight: a beam from the top of the stage and its pool on the floor.
const unsigned beam_node=face_node+display_singers;
const unsigned pool_node=beam_node+display_singers;
// Black fills under each figure's line art: its head and neck, then one per silhouette.
const unsigned head_fill_node=pool_node+display_singers;
const unsigned body_fill_node=head_fill_node+display_singers;
using Frame = opxy::draw::Frame<0,0,body_fill_node+display_singers*voice_count,0,16>;
struct DisplayState {
    opxy::draw::NoteTracker notes;
    opxy::u32 phase, previous_event;
    opxy::i32 pulse_age, eye_hold_age;
    // Carousel: where the ten-character ring stands, in Q20 ring steps.
    opxy::i32 turn_position, turn_velocity;
    opxy::u32 turn_initialized, turn_track;
    opxy::u32 startup_track, startup_initialized;
    opxy::i32 startup_age;
};
}
