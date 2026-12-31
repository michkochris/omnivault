! ==============================================================================
! Filename:    massive_test.f90
! Description: CCC Grouped Lexing & Parsing Corpus — Fortran 90+ (ccc_fortran)
! LICENSE:     GPLv3
! ==============================================================================

module ccc_math_mod
    use iso_fortran_env
    implicit none

    type :: vec3_t
        real :: x, y, z
    end type vec3_t

contains

    subroutine scale_vec(v, factor)
        type(vec3_t), intent(inout) :: v
        real, intent(in) :: factor
        v%x = v%x * factor
        v%y = v%y * factor
        v%z = v%z * factor
    end subroutine scale_vec

    function dot_vec(a, b) result(res)
        type(vec3_t), intent(in) :: a, b
        real :: res
        res = a%x * b%x + a%y * b%y + a%z * b%z
    end function dot_vec

end module ccc_math_mod

program massive_fortran_demo
    use ccc_math_mod
    implicit none
    print *, "CCC Fortran Active"
end program massive_fortran_demo
