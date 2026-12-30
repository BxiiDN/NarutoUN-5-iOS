# Original test program, not derived from any game. It selects PAL output, computes a colour with
# integer and floating-point code, draws one full-screen sprite through GIF DMA, then waits for
# vblanks forever. The engine tests check the colour, the 50 Hz pacing and pause/stop.
    .set noreorder
    .set noat
    .text
    .globl _start
    .type _start, @function
_start:
    li      $4, 1               # SetGsCrt(interlaced, PAL, frame)
    li      $5, 3
    li      $6, 1
    li      $3, 2
    syscall
    nop

    lui     $8, 0x1200          # GS privileged registers
    li      $9, 0xFF65
    sd      $9, 0x00($8)        # PMODE: circuit 1 on
    li      $9, 0x1400
    sd      $9, 0x70($8)        # DISPFB1: base 0, width 640, PSMCT32
    lui     $9, 0x001B
    ori     $9, $9, 0xF9FF
    dsll32  $9, $9, 0
    lui     $10, 0x0183
    ori     $10, $10, 0x227C
    or      $9, $9, $10
    sd      $9, 0x80($8)        # DISPLAY1: 640x448

    jal     triangular          # 1 + 2 + ... + 15 = 120 -> red
    li      $4, 15
    move    $16, $2
    li      $9, 3               # 3.0 * 20.0 = 60 -> green
    mtc1    $9, $f1
    li      $9, 20
    mtc1    $9, $f2
    cvt.s.w $f1, $f1
    cvt.s.w $f2, $f2
    nop
    mul.s   $f3, $f1, $f2
    trunc.w.s $f3, $f3
    mfc1    $17, $f3
    nop

    sll     $17, $17, 8
    or      $16, $16, $17
    lui     $9, 0x80C8          # blue 200, alpha 0x80
    or      $16, $16, $9
    lui     $11, %hi(rgbaq)
    addiu   $11, $11, %lo(rgbaq)
    sw      $16, 0($11)

    lui     $8, 0x1000
    ori     $8, $8, 0xE000
    li      $9, 1
    sw      $9, 0($8)           # D_CTRL: DMA on
    lui     $8, 0x1000
    ori     $8, $8, 0xA000
    lui     $9, %hi(packet)
    addiu   $9, $9, %lo(packet)
    sw      $9, 0x10($8)        # MADR
    li      $9, 11
    sw      $9, 0x20($8)        # QWC
    li      $9, 0x101
    sw      $9, 0x00($8)        # CHCR: start, from memory

    lui     $8, 0x1200
1:  ld      $9, 0x1000($8)      # wait for the CSR vblank bit, then clear it
    andi    $9, $9, 8
    beqz    $9, 1b
    nop
    li      $9, 8
    sd      $9, 0x1000($8)
    b       1b
    nop
    .size _start, .-_start

    .globl triangular
    .type triangular, @function
triangular:
    move    $2, $0
2:  addu    $2, $2, $4
    addiu   $4, $4, -1
    bnez    $4, 2b
    nop
    jr      $31
    nop
    .size triangular, .-triangular

    .data
    .balign 16
packet:
    .word 0x0000800A, 0x10000000, 0x0000000E, 0     # GIFtag: 10 A+D writes, EOP
    .word 0x000A0000, 0x00000000, 0x4C, 0           # FRAME_1: base 0, width 640
    .word 0x00000000, 0x00000001, 0x4E, 0           # ZBUF_1: masked, it would overwrite the frame
    .word 0x027F0000, 0x01BF0000, 0x40, 0           # SCISSOR_1: 640x448
    .word 0x00000000, 0x00000000, 0x18, 0           # XYOFFSET_1
    .word 0x00000001, 0x00000000, 0x1A, 0           # PRMODECONT
    .word 0x00030000, 0x00000000, 0x47, 0           # TEST_1: depth always passes
    .word 0x00000006, 0x00000000, 0x00, 0           # PRIM: sprite
rgbaq:
    .word 0x00000000, 0x3F800000, 0x01, 0           # RGBAQ, colour filled in at run time
    .word 0x00000000, 0x00000000, 0x05, 0           # XYZ2 (0, 0)
    .word 0x1C002800, 0x00000000, 0x05, 0           # XYZ2 (640, 448)
