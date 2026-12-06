import pathlib
import struct
import sys
import tempfile
import unittest
import subprocess

ROOT=pathlib.Path(__file__).resolve().parents[1]
EXE = pathlib.Path(sys.argv.pop(1)).resolve() if len(sys.argv)>1 else ROOT/'assembler'

class AssemblyError(ValueError): pass

def assemble(source):
    with tempfile.TemporaryDirectory() as d:
        p=pathlib.Path(d)/'input.s'
        p.write_text(source,encoding='utf-8')
        proc=subprocess.run([str(EXE),str(p)],capture_output=True,text=True)
        if proc.returncode: raise AssemblyError(proc.stderr)
        return p.with_suffix('.bin').read_bytes(),p.with_suffix('.lst').read_text(),proc.stderr


def words(s,n):
    return list(struct.unpack('<'+'I'*n,assemble(s)[0][:4*n]))

class Tests(unittest.TestCase):
    def test_known_encodings(self):
        self.assertEqual(words('nop\nadd t0,a0,a1\nsw t0,8(sp)\nbeq a0,a1,8\nret',5),
                         [0x13,0x00b502b3,0x00512423,0x00b50463,0x00008067])
    def test_li(self):
        self.assertEqual(words('li t0,2047\nli t0,-2048\nli t0,0x12345fff\nli t0,0xff200000\nli t0,0xffffffff',8),
                         [0x7ff00293,0x80000293,0x123462b7,0xfff28293,0xff2002b7,0x00028293,0x000002b7,0xfff28293])
    def test_forward_and_back(self):
        self.assertEqual(words('j target\nnop\ntarget: bne x0,x0,target\nj target',4),[0x0080006f,0x13,0x00001063,0xffdff06f])
    def test_la(self):
        self.assertEqual(words('la t0,target\n.data\ntarget: .word 0',2),[0x00000297,0x01028293])
    def test_layout(self):
        code=''' .data
first: .byte 1,2,255
.align 2
.word later
.text
_start: nop
.text
later: ret
.data
.ascii "#," 
.asciz "a\\n"
.bss
.align 4
buffer: .space 32
'''
        image,listing,w=assemble(code)
        self.assertEqual(image[8:16],b'\0'*8)
        self.assertEqual(image[16:],b'\x01\x02\xff\0\x04\x00\x01\0#,a\n\0')
        for name,addr in [('_data_start',0x10010),('_bss_start',0x10020),('_bss_end',0x10040),('buffer',0x10020)]:
            self.assertRegex(listing,rf'{name}\s+{addr:08X}')
    def test_forward_li_constant_size(self):
        self.assertEqual(words('li a0, target-target\ntarget: nop',2),[0x00000513,0x13])
    def test_expr_and_csr(self):
        self.assertEqual(words(".equ IRQ,16\nli t0,(1 << IRQ) | 1\ncsrs mie,t0\ncsrsi mstatus,8\naddi a0,a0,-'a'+10",5),
                         [0x000102b7,0x00128293,0x3042a073,0x30046073,0xfa950513])
    def test_invalid(self):
        cases=['j nowhere','x: nop\nx: nop','.equ A,1\n.equ A,2','addi t0,t0,2048','addi t0,t0,-2049','slli t0,t0,32','lw x32,0(sp)','sw t0,4096(sp)','add t0,t1','beq x0,x0,3','beq x0,x0,4096','jal x0,1048576','jal x0,1','csrrwi x0,mstatus,32','csrrw x0,4096,x0','fadd.s f0,f1,f2','.section .text','.bss\n.word 1','.byte 256','.half 65536','.word 4294967296','li a0,missing','lui a0,1048576','nop x0','.space -1','.byte 1\nnop']
        for s in cases:
            with self.subTest(s=s):
                with self.assertRaises(AssemblyError): assemble(s)
    def test_no_output_on_error(self):
        with tempfile.TemporaryDirectory() as d:
            p=pathlib.Path(d)/'bad.s';p.write_text('j nowhere')
            proc=subprocess.run([str(EXE),str(p)],capture_output=True)
            self.assertNotEqual(proc.returncode,0)
            self.assertFalse(p.with_suffix('.bin').exists())
    def test_examples(self):
        for p in sorted((ROOT/'examples').glob('asm_example*.s')):
            with self.subTest(example=p.name):
                data,_,_=assemble(p.read_text())
                self.assertEqual(data,(ROOT/'output'/p.with_suffix('.bin').name).read_bytes())

if __name__=='__main__': unittest.main(verbosity=2)
