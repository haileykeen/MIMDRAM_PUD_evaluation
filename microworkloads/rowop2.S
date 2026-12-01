/* rowop2.S -- adds the XOR row op (decoder opcode 0x5f) that upstream rowop.S does not define.
 * Same encoding as the other wrappers: 0x0F 0x04, 16-bit opcode number, ret.
 * Calling convention: rowop_xor(void *dst, void *src1, void *src2), each an 8 KB row. */
#define TWO_BYTE_OP(name, number)         \
        .globl name;                      \
        .func name;                       \
name:                                     \
        .byte 0x0F, 0x04;                 \
        .word number;                     \
        ret;                              \
        .endfunc;

TWO_BYTE_OP(rowop_xor, 0x5f)
