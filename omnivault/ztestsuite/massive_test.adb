-- Filename:    massive_test.adb
-- Description: CCC Grouped Lexing & Parsing Corpus — Ada / GNAT (ccc_ada)
-- LICENSE:     GPLv3

with Ada.Text_IO;
use Ada.Text_IO;

package body Massive_Ada_Test is

   type Rescue_State is (Nominal, Faulted, Repaired);

   procedure Log_Status (Code : Integer; Verbose : Boolean) is
   begin
      if Verbose then
         Put_Line ("CCC Ada Status:" & Integer'Image (Code));
      end if;
   end Log_Status;

   function Mix_Hash (A : Integer; B : Integer; C : Integer) return Integer is
   begin
      return A * 31 + B + C;
   end Mix_Hash;

end Massive_Ada_Test;
