package FFI::C89;
use strict;
use warnings;
use Exporter 'import';

our @EXPORT_OK = qw(cdef_compile cdef_destroy cdef_sizeof cdef_offsetof cdef_enum_val cdef_new_buf cdef_pack_int cdef_pack_f64 cdef_pack_bytes cdef_unpack_i64 cdef_unpack_f64 cdef_unpack_bytes);

sub cdef_compile ($src) {
    return FFI::C89::_compile($src);
}

sub cdef_destroy ($reg) {
    return FFI::C89::_destroy($reg);
}

sub cdef_sizeof ($reg, $sname) {
    return FFI::C89::_sizeof($reg, $sname);
}

sub cdef_offsetof ($reg, $sname, $fname) {
    return FFI::C89::_offsetof($reg, $sname, $fname);
}

sub cdef_enum_val ($reg, $ename) {
    return FFI::C89::_enum_val($reg, $ename);
}

sub cdef_new_buf ($reg, $sname) {
    my $sz = FFI::C89::_sizeof($reg, $sname);
    return FFI::C89::_new_buf($sz);
}

sub cdef_pack_int ($reg, $buf, $sname, $fname, $val) {
    return FFI::C89::_pack_int($reg, $buf, $sname, $fname, $val);
}

sub cdef_pack_f64 ($reg, $buf, $sname, $fname, $val) {
    return FFI::C89::_pack_f64($reg, $buf, $sname, $fname, $val);
}

sub cdef_pack_bytes ($reg, $buf, $sname, $fname, $bytes) {
    return FFI::C89::_pack_bytes($reg, $buf, $sname, $fname, $bytes);
}

sub cdef_unpack_i64 ($reg, $buf, $sname, $fname) {
    return FFI::C89::_unpack_i64($reg, $buf, $sname, $fname);
}

sub cdef_unpack_f64 ($reg, $buf, $sname, $fname) {
    return FFI::C89::_unpack_f64($reg, $buf, $sname, $fname);
}

sub cdef_unpack_bytes ($reg, $buf, $sname, $fname) {
    return FFI::C89::_unpack_bytes($reg, $buf, $sname, $fname);
}

1;
