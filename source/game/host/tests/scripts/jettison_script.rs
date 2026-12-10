//! The host API for Jettison's scripts, generated from the reflection tables of the game that wrote
//! it (Script::RustModule): the imports a script may be granted, and the game's types a script
//! sees, laid out as the host copies them in and out of a script's memory, under the names the C
//! header gives them. Do not edit it; write it again from the game, which the shell does with
//! its console's "script_bindings <directory>".
//!
//! A script is a no_std crate of one file, built as a cdylib for wasm32-unknown-unknown with
//! panic=abort and linked by wasm-ld, which takes this module in with
//!     #[path = "jettison_script.rs"] mod jettison;
//! Its handlers and inputs are exported by name, #[unsafe(export_name = "...")] pub extern "C" fn,
//! and its definition (defs/scripts/<name>.yaml) names them, with what it is granted. A module that
//! imports what it is not granted is refused as it loads; a function here is imported only by a
//! script that calls it. The module brings the crate's panic handler, a trap.
#![allow(non_camel_case_types, non_upper_case_globals, non_snake_case, dead_code)]

use core::marker::PhantomData;
use core::mem::{offset_of, size_of};
use core::slice;

pub type jettison_entity = u32;
pub const JETTISON_NO_ENTITY: jettison_entity = 0xffff_ffff;

/// A string's bytes, not terminated, and their count: the memory's they are in, for its lifetime.
/// An event's strings are the host's copy, valid for the handler's call; a read's, for f's.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct jettison_string<'a> {
    data: *const u8,
    size: u32,
    text: PhantomData<&'a [u8]>,
}
impl<'a> jettison_string<'a> {
    pub const fn new(text: &'a str) -> Self {
        Self { data: text.as_ptr(), size: text.len() as u32, text: PhantomData }
    }
    /// # Safety
    /// The host checks what a script sends, but a string read here must be size bytes at data.
    pub const unsafe fn from_raw(data: *const u8, size: u32) -> Self {
        Self { data, size, text: PhantomData }
    }
    pub fn as_bytes(&self) -> &'a [u8] {
        if self.size == 0 { &[] } else { unsafe { slice::from_raw_parts(self.data, self.size as usize) } }
    }
    /// The text, or nothing where it is not UTF-8.
    pub fn as_str(&self) -> &'a str {
        core::str::from_utf8(self.as_bytes()).unwrap_or("")
    }
}

#[repr(C)] #[derive(Clone, Copy)] pub struct jettison_vec2 { pub x: f32, pub y: f32 }
#[repr(C)] #[derive(Clone, Copy)] pub struct jettison_vec3 { pub x: f32, pub y: f32, pub z: f32 }
#[repr(C)] #[derive(Clone, Copy)] pub struct jettison_vec4 { pub x: f32, pub y: f32, pub z: f32, pub w: f32 }
#[repr(C)] #[derive(Clone, Copy)] pub struct jettison_dvec2 { pub x: f64, pub y: f64 }
#[repr(C)] #[derive(Clone, Copy)] pub struct jettison_dvec3 { pub x: f64, pub y: f64, pub z: f64 }
#[repr(C)] #[derive(Clone, Copy)] pub struct jettison_dvec4 { pub x: f64, pub y: f64, pub z: f64, pub w: f64 }
#[repr(C)] #[derive(Clone, Copy)] pub struct jettison_quat { pub x: f32, pub y: f32, pub z: f32, pub w: f32 }
#[repr(C)] #[derive(Clone, Copy)] pub struct jettison_dquat { pub x: f64, pub y: f64, pub z: f64, pub w: f64 }

pub const JETTISON_DEBUG: i32 = 0;
pub const JETTISON_INFO: i32 = 1;
pub const JETTISON_WARNING: i32 = 2;
pub const JETTISON_ERROR: i32 = 3;

#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! {
    core::arch::wasm32::unreachable()
}

/// Dock.BerthGiven
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Dock_BerthGiven {
    pub vehicle: jettison_entity,
    pub platform: jettison_entity,
    pub berth: jettison_entity,
    pub number: u32,
}
const _: () = assert!(size_of::<Dock_BerthGiven>() == 16);
const _: () = assert!(offset_of!(Dock_BerthGiven, vehicle) == 0);
const _: () = assert!(offset_of!(Dock_BerthGiven, platform) == 4);
const _: () = assert!(offset_of!(Dock_BerthGiven, berth) == 8);
const _: () = assert!(offset_of!(Dock_BerthGiven, number) == 12);

/// Sim.ReasonValue
pub type Sim_ReasonValue = u8;
pub const Sim_ReasonValue_Integer: Sim_ReasonValue = 0;
pub const Sim_ReasonValue_Entity: Sim_ReasonValue = 1;
pub const Sim_ReasonValue_Identifier: Sim_ReasonValue = 2;

/// Sim.ReasonArgument
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Sim_ReasonArgument<'a> {
    pub kind: Sim_ReasonValue,
    pub integer: i64,
    pub entity: jettison_entity,
    pub identifier: jettison_string<'a>,
    pub definition: jettison_string<'a>,
}
const _: () = assert!(size_of::<Sim_ReasonArgument>() == 40);
const _: () = assert!(offset_of!(Sim_ReasonArgument, kind) == 0);
const _: () = assert!(offset_of!(Sim_ReasonArgument, integer) == 8);
const _: () = assert!(offset_of!(Sim_ReasonArgument, entity) == 16);
const _: () = assert!(offset_of!(Sim_ReasonArgument, identifier) == 20);
const _: () = assert!(offset_of!(Sim_ReasonArgument, definition) == 28);

/// The items, and their count: the memory's they are in, for its lifetime.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct jettison_array_Sim_ReasonArgument<'a> {
    data: *const Sim_ReasonArgument<'a>,
    size: u32,
    items: PhantomData<&'a [Sim_ReasonArgument<'a>]>,
}
impl<'a> jettison_array_Sim_ReasonArgument<'a> {
    pub const fn new(items: &'a [Sim_ReasonArgument<'a>]) -> Self {
        Self { data: items.as_ptr(), size: items.len() as u32, items: PhantomData }
    }
    pub fn as_slice(&self) -> &'a [Sim_ReasonArgument<'a>] {
        if self.size == 0 { &[] } else { unsafe { slice::from_raw_parts(self.data, self.size as usize) } }
    }
}

/// Sim.Reason
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Sim_Reason<'a> {
    pub key: jettison_string<'a>,
    pub arguments: jettison_array_Sim_ReasonArgument<'a>,
}
const _: () = assert!(size_of::<Sim_Reason>() == 16);
const _: () = assert!(offset_of!(Sim_Reason, key) == 0);
const _: () = assert!(offset_of!(Sim_Reason, arguments) == 8);

/// Dock.BerthRefused
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Dock_BerthRefused<'a> {
    pub vehicle: jettison_entity,
    pub platform: jettison_entity,
    pub reason: Sim_Reason<'a>,
}
const _: () = assert!(size_of::<Dock_BerthRefused>() == 24);
const _: () = assert!(offset_of!(Dock_BerthRefused, vehicle) == 0);
const _: () = assert!(offset_of!(Dock_BerthRefused, platform) == 4);
const _: () = assert!(offset_of!(Dock_BerthRefused, reason) == 8);

/// Dock.Landed
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Dock_Landed {
    pub vehicle: jettison_entity,
    pub platform: jettison_entity,
    pub berth: jettison_entity,
    pub number: u32,
}
const _: () = assert!(size_of::<Dock_Landed>() == 16);
const _: () = assert!(offset_of!(Dock_Landed, vehicle) == 0);
const _: () = assert!(offset_of!(Dock_Landed, platform) == 4);
const _: () = assert!(offset_of!(Dock_Landed, berth) == 8);
const _: () = assert!(offset_of!(Dock_Landed, number) == 12);

/// Dock.Left
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Dock_Left {
    pub vehicle: jettison_entity,
    pub platform: jettison_entity,
    pub berth: jettison_entity,
    pub number: u32,
}
const _: () = assert!(size_of::<Dock_Left>() == 16);
const _: () = assert!(offset_of!(Dock_Left, vehicle) == 0);
const _: () = assert!(offset_of!(Dock_Left, platform) == 4);
const _: () = assert!(offset_of!(Dock_Left, berth) == 8);
const _: () = assert!(offset_of!(Dock_Left, number) == 12);

/// Space.CruiseBrokenOff
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_CruiseBrokenOff<'a> {
    pub ship: jettison_entity,
    pub body: jettison_string<'a>,
}
const _: () = assert!(size_of::<Space_CruiseBrokenOff>() == 12);
const _: () = assert!(offset_of!(Space_CruiseBrokenOff, ship) == 0);
const _: () = assert!(offset_of!(Space_CruiseBrokenOff, body) == 4);

/// Space.CruiseEnded
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_CruiseEnded<'a> {
    pub ship: jettison_entity,
    pub body: jettison_string<'a>,
}
const _: () = assert!(size_of::<Space_CruiseEnded>() == 12);
const _: () = assert!(offset_of!(Space_CruiseEnded, ship) == 0);
const _: () = assert!(offset_of!(Space_CruiseEnded, body) == 4);

/// Space.CruiseRefused
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_CruiseRefused<'a> {
    pub ship: jettison_entity,
    pub body: jettison_string<'a>,
    pub reason: Sim_Reason<'a>,
}
const _: () = assert!(size_of::<Space_CruiseRefused>() == 28);
const _: () = assert!(offset_of!(Space_CruiseRefused, ship) == 0);
const _: () = assert!(offset_of!(Space_CruiseRefused, body) == 4);
const _: () = assert!(offset_of!(Space_CruiseRefused, reason) == 12);

/// Space.CruiseStarted
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_CruiseStarted<'a> {
    pub ship: jettison_entity,
    pub body: jettison_string<'a>,
    pub seconds: f64,
    pub metres: f64,
    pub arrivalStep: u64,
}
const _: () = assert!(size_of::<Space_CruiseStarted>() == 40);
const _: () = assert!(offset_of!(Space_CruiseStarted, ship) == 0);
const _: () = assert!(offset_of!(Space_CruiseStarted, body) == 4);
const _: () = assert!(offset_of!(Space_CruiseStarted, seconds) == 16);
const _: () = assert!(offset_of!(Space_CruiseStarted, metres) == 24);
const _: () = assert!(offset_of!(Space_CruiseStarted, arrivalStep) == 32);

/// Space.GatePassed
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_GatePassed<'a> {
    pub ship: jettison_entity,
    pub gate: jettison_entity,
    pub reason: Sim_Reason<'a>,
}
const _: () = assert!(size_of::<Space_GatePassed>() == 24);
const _: () = assert!(offset_of!(Space_GatePassed, ship) == 0);
const _: () = assert!(offset_of!(Space_GatePassed, gate) == 4);
const _: () = assert!(offset_of!(Space_GatePassed, reason) == 8);

/// Space.OnLane
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_OnLane<'a> {
    pub from: u64,
    pub departure: jettison_string<'a>,
    pub to: u64,
    pub arrival: jettison_string<'a>,
    pub arrivalStep: u64,
}
const _: () = assert!(size_of::<Space_OnLane>() == 40);
const _: () = assert!(offset_of!(Space_OnLane, from) == 0);
const _: () = assert!(offset_of!(Space_OnLane, departure) == 8);
const _: () = assert!(offset_of!(Space_OnLane, to) == 16);
const _: () = assert!(offset_of!(Space_OnLane, arrival) == 24);
const _: () = assert!(offset_of!(Space_OnLane, arrivalStep) == 32);

/// Space.LaneEntered
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_LaneEntered<'a> {
    pub entity: jettison_entity,
    pub lane: Space_OnLane<'a>,
    pub transitSeconds: f64,
}
const _: () = assert!(size_of::<Space_LaneEntered>() == 56);
const _: () = assert!(offset_of!(Space_LaneEntered, entity) == 0);
const _: () = assert!(offset_of!(Space_LaneEntered, lane) == 8);
const _: () = assert!(offset_of!(Space_LaneEntered, transitSeconds) == 48);

/// Space.LaneLeft
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_LaneLeft<'a> {
    pub entity: jettison_entity,
    pub system: u64,
    pub arrival: jettison_string<'a>,
}
const _: () = assert!(size_of::<Space_LaneLeft>() == 24);
const _: () = assert!(offset_of!(Space_LaneLeft, entity) == 0);
const _: () = assert!(offset_of!(Space_LaneLeft, system) == 8);
const _: () = assert!(offset_of!(Space_LaneLeft, arrival) == 16);

/// Space.LaneRefused
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_LaneRefused<'a> {
    pub entity: jettison_entity,
    pub jumpPoint: jettison_string<'a>,
    pub reason: Sim_Reason<'a>,
}
const _: () = assert!(size_of::<Space_LaneRefused>() == 28);
const _: () = assert!(offset_of!(Space_LaneRefused, entity) == 0);
const _: () = assert!(offset_of!(Space_LaneRefused, jumpPoint) == 4);
const _: () = assert!(offset_of!(Space_LaneRefused, reason) == 12);

/// Space.TransitCleared
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_TransitCleared {
    pub ship: jettison_entity,
    pub gate: jettison_entity,
    pub toll: i64,
    pub lapses: u64,
}
const _: () = assert!(size_of::<Space_TransitCleared>() == 24);
const _: () = assert!(offset_of!(Space_TransitCleared, ship) == 0);
const _: () = assert!(offset_of!(Space_TransitCleared, gate) == 4);
const _: () = assert!(offset_of!(Space_TransitCleared, toll) == 8);
const _: () = assert!(offset_of!(Space_TransitCleared, lapses) == 16);

/// Space.TransitLapsed
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_TransitLapsed {
    pub ship: jettison_entity,
    pub gate: jettison_entity,
}
const _: () = assert!(size_of::<Space_TransitLapsed>() == 8);
const _: () = assert!(offset_of!(Space_TransitLapsed, ship) == 0);
const _: () = assert!(offset_of!(Space_TransitLapsed, gate) == 4);

/// Space.TransitQueued
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_TransitQueued {
    pub ship: jettison_entity,
    pub gate: jettison_entity,
    pub place: u32,
}
const _: () = assert!(size_of::<Space_TransitQueued>() == 12);
const _: () = assert!(offset_of!(Space_TransitQueued, ship) == 0);
const _: () = assert!(offset_of!(Space_TransitQueued, gate) == 4);
const _: () = assert!(offset_of!(Space_TransitQueued, place) == 8);

/// Space.TransitRefused
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_TransitRefused<'a> {
    pub ship: jettison_entity,
    pub gate: jettison_entity,
    pub reason: Sim_Reason<'a>,
}
const _: () = assert!(size_of::<Space_TransitRefused>() == 24);
const _: () = assert!(offset_of!(Space_TransitRefused, ship) == 0);
const _: () = assert!(offset_of!(Space_TransitRefused, gate) == 4);
const _: () = assert!(offset_of!(Space_TransitRefused, reason) == 8);

/// Space.TransitSent
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Space_TransitSent {
    pub ship: jettison_entity,
    pub gate: jettison_entity,
    pub toll: i64,
}
const _: () = assert!(size_of::<Space_TransitSent>() == 16);
const _: () = assert!(offset_of!(Space_TransitSent, ship) == 0);
const _: () = assert!(offset_of!(Space_TransitSent, gate) == 4);
const _: () = assert!(offset_of!(Space_TransitSent, toll) == 8);

/// Transit.PassageEnded
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Transit_PassageEnded {
    pub entity: jettison_entity,
}
const _: () = assert!(size_of::<Transit_PassageEnded>() == 4);
const _: () = assert!(offset_of!(Transit_PassageEnded, entity) == 0);

/// Transit.PortalLeft
#[repr(C)]
#[derive(Clone, Copy)]
pub struct Transit_PortalLeft<'a> {
    pub entity: jettison_entity,
    pub frame: u64,
    pub exit: jettison_string<'a>,
}
const _: () = assert!(size_of::<Transit_PortalLeft>() == 24);
const _: () = assert!(offset_of!(Transit_PortalLeft, entity) == 0);
const _: () = assert!(offset_of!(Transit_PortalLeft, frame) == 8);
const _: () = assert!(offset_of!(Transit_PortalLeft, exit) == 16);

#[link(wasm_import_module = "jettison")]
unsafe extern "C" {
    /// Granted by "log": a line in the game's log, under the script's name.
    #[link_name = "log"]
    pub fn jettison_log(severity: i32, text: *const u8, size: u32);
    /// For a script that answers inputs, and only while it answers one: the option's input of
    /// that name, as the game works it out. A name the game does not know traps.
    #[link_name = "input"]
    pub fn jettison_input(name: *const u8, size: u32) -> f64;
    /// Granted by "store": keeps the bytes under the key, for this script alone and in the
    /// game's saves; no bytes take the key away. A store past the script's keys or bytes
    /// traps, as does one while it answers an input.
    #[link_name = "store"]
    pub fn jettison_store(key: *const u8, key_size: u32, data: *const u8, size: u32);
    /// Granted by "store": copies what is kept under the key into the buffer, as much as
    /// fits, and returns how many bytes are kept, or -1 for none.
    #[link_name = "load"]
    pub fn jettison_load(key: *const u8, key_size: u32, buffer: *mut u8, capacity: u32) -> i32;
}

pub fn log(severity: i32, text: &str) {
    unsafe { jettison_log(severity, text.as_ptr(), text.len() as u32) }
}

pub fn input(name: &str) -> f64 {
    unsafe { jettison_input(name.as_ptr(), name.len() as u32) }
}

pub fn store(key: &str, data: &[u8]) {
    unsafe { jettison_store(key.as_ptr(), key.len() as u32, data.as_ptr(), data.len() as u32) }
}

/// How many bytes are kept under the key, as much of them as fits copied into the buffer.
pub fn load(key: &str, buffer: &mut [u8]) -> Option<usize> {
    let kept = unsafe {
        jettison_load(key.as_ptr(), key.len() as u32, buffer.as_mut_ptr(), buffer.len() as u32)
    };
    if kept < 0 { None } else { Some(kept as usize) }
}

/// The layout of each type above, which the host checks a module's against as it loads: one
/// built against other bindings is refused for a type it uses whose layout has changed.
#[used]
#[unsafe(link_section = "jettison_layouts")]
static JETTISON_LAYOUTS: [u8; 667] = *b"\
    Dock.BerthGiven 7368ddfef0848a11\n\
    Dock.BerthRefused d3527730a1931245\n\
    Dock.Landed cb77b664cfc664ab\n\
    Dock.Left a916296f1c5201d6\n\
    Space.CruiseBrokenOff cf1895342281778d\n\
    Space.CruiseEnded 671650069875db73\n\
    Space.CruiseRefused b3db936e1b4241fe\n\
    Space.CruiseStarted 10cd0693f869a64e\n\
    Space.GatePassed 8f00891a1c46a976\n\
    Space.LaneEntered 4bd072249bf26cf6\n\
    Space.LaneLeft 066580b320619a13\n\
    Space.LaneRefused 5a51114c7a16c072\n\
    Space.TransitCleared 4361167f72d98c74\n\
    Space.TransitLapsed 8d6c3b4099c3d33a\n\
    Space.TransitQueued 4875d7c8c729f1b8\n\
    Space.TransitRefused cd44db346099fb0c\n\
    Space.TransitSent 488e17155f21e6bb\n\
    Transit.PassageEnded 217f91cc43c98ecf\n\
    Transit.PortalLeft c8861c06b0e478cb\n\
";
