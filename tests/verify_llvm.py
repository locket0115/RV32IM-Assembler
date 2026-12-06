"""Optional verification only: requires clang, ld.lld, llvm-objcopy on PATH."""
import pathlib
import subprocess
import tempfile
import sys
import re
ROOT=pathlib.Path(__file__).resolve().parents[1]
EXE=pathlib.Path(sys.argv[1]).resolve() if len(sys.argv)>1 else ROOT/"assembler"

LINKER='''ENTRY(_start)
SECTIONS {
 . = 0x10000;
 .text : { *(.text) }
 . = ALIGN(16);
 .data : { *(.data) }
 . = ALIGN(16);
 .bss (NOLOAD) : { *(.bss) }
 /DISCARD/ : { *(.riscv.attributes) *(.comment) }
}'''

def reference(source,d):
    src=d/'ref.s'; obj=d/'ref.o'; elf=d/'ref.elf'; binary=d/'ref.bin'; script=d/'layout.ld'
    src.write_text(source);script.write_text(LINKER)
    subprocess.run(['clang','--target=riscv32','-march=rv32im_zicsr','-mabi=ilp32','-mno-relax','-c',str(src),'-o',str(obj)],check=True)
    subprocess.run(['ld.lld','-m','elf32lriscv','--no-relax','-T',str(script),str(obj),'-o',str(elf)],check=True)
    subprocess.run(['llvm-objcopy','-O','binary',str(elf),str(binary)],check=True)
    return binary.read_bytes()

def all_real():
    lines=['.text','.global _start','_start:']
    lines += [f'{n} t0,t1,t2' for n in 'add sub sll slt sltu xor srl sra or and mul mulh mulhsu mulhu div divu rem remu'.split()]
    lines += [f'{n} t0,t1,-17' for n in 'addi slti sltiu xori ori andi'.split()]
    lines += [f'{n} t0,t1,31' for n in 'slli srli srai'.split()]
    lines += [f'{n} t0,-16(sp)' for n in 'lb lh lw lbu lhu sb sh sw'.split()]
    lines += [f'{n} t0,t1,target' for n in 'beq bne blt bge bltu bgeu'.split()]
    lines += ['lui t0,0xff200','auipc t0,0x80000','jal ra,target','jalr ra,0(t0)']
    lines += [f'{n} t0,mstatus,'+('31' if n.endswith('i') else 't1') for n in 'csrrw csrrs csrrc csrrwi csrrsi csrrci'.split()]
    lines += 'ecall ebreak fence mret wfi'.split()
    assert len(lines)-3==56
    return '\n'.join(lines+['target: addi x0,x0,0','.data','.word 0'])+'\n'

def normalize_li(source, listing):
    # Match the assignment's two-instruction li rule (LLVM may optimize it).
    # Keep original labels and all other source lines intact.
    rows=listing.splitlines()
    expansions=[]
    pattern=r'^((?:[A-Za-z_.][A-Za-z0-9_.]*\s*:\s*)*)li\s+'
    for i,row in enumerate(rows):
        m=re.match(r'^[0-9A-F]{8}\s+[0-9A-F]{8}\s+(.*?)\s+\[([^\[\]]+)\]$',row)
        if not m or not re.match(pattern,m[1]): continue
        ins=[m[2]]
        if ins[0].startswith('lui '):
            ins.append(re.search(r'\[([^\[\]]+)\]$',rows[i+1])[1])
        expansions.append(ins)
    result=[]
    it=iter(expansions)
    for line in source.splitlines():
        m=re.match(pattern,line.strip())
        if m:
            if m[1].strip(): result.append(m[1].strip())
            result.extend(next(it))
        else: result.append(line)
    assert next(it,None) is None
    return '\n'.join(result)+'\n'

with tempfile.TemporaryDirectory() as tmp:
    d=pathlib.Path(tmp)
    src=d/'test.s'; src.write_text(all_real())
    subprocess.run([str(EXE),str(src)],check=True)
    assert src.with_suffix('.bin').read_bytes()==reference(all_real(),d)
    print('56 real instructions: exact match')
    for example in sorted((ROOT/'examples').glob('asm_example*.s')):
        src=d/example.name
        source=example.read_text(encoding='utf-8')
        src.write_text(source,encoding='utf-8')
        subprocess.run([str(EXE),str(src)],check=True)
        actual=src.with_suffix('.bin').read_bytes()
        normalized=normalize_li(source,src.with_suffix('.lst').read_text(encoding='utf-8'))
        assert actual==reference(normalized,d),example.name
        print(f'{example.name}: {len(actual)} bytes, exact match')
