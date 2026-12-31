// Filename:    massive_test.rs
// Description: CCC Grouped Lexing & Parsing Corpus — Rust (ccc_rust)
// LICENSE:     GPLv3

mod ccc_layer0;

use core::ffi::c_int;
use core::slice::from_raw_parts;

pub struct ArenaView {
    pub used: usize,
    pub cap: usize,
}

pub trait Emitter {
    fn emit(&self, code: u32) -> i32;
}

impl ArenaView {
    pub fn remaining(&self) -> usize {
        self.cap - self.used
    }
}

extern "C" fn ccc_rust_ffi_checksum(ptr: *const u8, len: usize) -> c_int {
    let _ = (ptr, len);
    0
}
