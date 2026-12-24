//! The example policy script: of the trades the ship might make, what each makes an hour, less for a
//! long way and for old prices. Every fact is a whole number from 0 to 10,000, and so is the score.
#![no_std]

// A mod of its own keeps a copy beside it, written by the client's console: script_bindings <directory>.
#[path = "../../../source/game/host/tests/scripts/jettison_script.rs"]
mod jettison;

use jettison::input;

const FULL: i64 = 10_000;

fn fact(name: &str) -> i64 {
    input(name) as i64
}

#[unsafe(export_name = "score")]
pub extern "C" fn score() -> f64 {
    let oldest = fact("sourceAge").max(fact("destinationAge"));
    let near = FULL - fact("duration");
    let sure = FULL - oldest;

    // A score of 0 refuses a trade, and any the ship is offered is better than none.
    (fact("rate") * near / FULL * sure / FULL).max(1) as f64
}
