//! The host suite's mod script: a number kept by key, which a server's snapshot holds and its
//! recovery gives back. Built against the bindings Manifest's types make (jettison_script.rs, which
//! the suite checks are this build's), so it carries their layouts.
#![no_std]

#[path = "jettison_script.rs"]
mod jettison;

use jettison::*;

const KEY: &str = "count";

#[unsafe(export_name = "remember")]
pub extern "C" fn remember(value: i32) {
    store(KEY, &value.to_le_bytes());
}

/// The number kept, -1 for none.
#[unsafe(export_name = "recall")]
pub extern "C" fn recall() -> i32 {
    let mut bytes = [0u8; 4];
    if load(KEY, &mut bytes) == Some(bytes.len()) { i32::from_le_bytes(bytes) } else { -1 }
}
