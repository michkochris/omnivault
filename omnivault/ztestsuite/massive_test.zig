// Filename:    massive_test.zig
// Description: CCC Grouped Lexing & Parsing Corpus — Zig (ccc_zig)
// LICENSE:     GPLv3

const std = @import("std");
const builtin = @import("builtin");

pub const TargetProfile = struct {
    arch_bits: u32,
    little_endian: bool,
};

pub const StageKind = enum {
    lex,
    parse,
    ir,
    codegen,
};

export fn ccc_zig_checksum(a: u64, b: u64) u64 {
    return (a ^ b) +% 42;
}

pub fn describeStage(stage: StageKind) u32 {
    return @intFromEnum(stage);
}
