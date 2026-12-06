# RV32IM Assembler

시스템소프트웨어 과제용 RV32I + M + Zicsr 어셈블러. 입력 `.s`를 CPUlator RISC-V DE10-Lite에서 로드할 수 있는 raw `.bin`과 디버깅용 `.lst`로 변환한다. C++17 표준 라이브러리만 사용한다. 어셈블러 실행에 Python이나 LLVM은 필요하지 않다. 테스트 스크립트에서만 Python을 사용한다.

## 실행

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic assembler.cpp -o assembler
./assembler examples/asm_example1.s -o output/asm_example1.bin
./assembler examples/asm_example2.s -o output/asm_example2.bin
./assembler examples/asm_example3.s -o output/asm_example3.bin
./assembler examples/asm_example4.s -o output/asm_example4.bin
```

`-o`를 생략하면 입력 파일과 같은 경로에 `.bin`을 만든다. `.lst`는 기본 생성되며 `--no-listing`으로 생략한다. 오류가 발생하면 종료 코드 1과 원본 줄 번호를 표시하고 새로운 바이너리는 쓰지 않는다. 이전 실행에서 만들어진 파일은 남아 있을 수 있으므로 오류가 난 경우 기존 출력은 사용하지 말 것.

Windows에서 MinGW g++를 사용하면 `g++ -std=c++17 -O2 assembler.cpp -o assembler.exe`로 빌드하고, PowerShell에서 `./assembler.exe examples/asm_example1.s -o output/asm_example1.bin`으로 실행한다.

## CPUlator 실행

1. https://cpulator.01xz.net/?sys=rv32-de10-lite 에 접속하고 RISC-V DE10-Lite 시스템을 선택한다.
2. Memory 창의 **Load/Save Memory...** 메뉴에서 파일 로드(Load), raw binary 형식을 선택한다. 시작 주소 `0x00010000`을 지정하여 `.bin`을 로드한다. (UI 명칭은 버전에 따라 달라질 수 있다.)
3. Registers 창에서 `pc`를 `0x00010000`으로 설정한다. Disassembly에서 첫 명령이 `.lst`와 같은지 확인한다.
4. Continue(F3)로 실행한다. 새 예제를 시험할 때는 CPU/장치 상태를 초기화한 후 다시 로드한다.

`.bin`은 ELF 파일이 아니므로 File > Load ELF Executable 메뉴에 넣지 않는다. Compile and Load는 CPUlator 자체 어셈블러를 실행하므로 직접 구현한 어셈블러의 검증을 대신하지 못한다.

| 예제 | 검증해야 할 실제 장치 동작 |
|---|---|
| 1 | KEY0 눌렀다 떼기: 스톱워치 시작/정지. KEY1 리셋. HEX 표시 변화 |
| 2 | KEY0 눌렀다 떼기: 시작. LEDR9 점등 후 KEY0 다시 입력. HEX/UART 반응 시간 확인. 조기 입력 FAIL |
| 3 | VGA 공 이동 및 반사. SW2-0 속도 변경, KEY0 색 변경, KEY1 카운터 초기화 |
| 4 | JTAG UART에 `HELP`, `LED 0x155`, `HEX 1234`, `SW`, `TIMER 500`, `TIMER 0`을 한 줄씩 입력 |

CPUlator 공식 문서: https://cpulator.01xz.net/doc/

## 파일 구조

- `assembler.cpp`: 파서, 레이아웃, 가상 명령 확장, 인코더, 출력 처리
- `examples/`: 제공 예제 4개의 원본 (수정하지 않음)
- `output/`: 예제별 `.bin`, `.lst`
- `tests/test_assembler.py`: 표준 라이브러리 기반 단위/오류 테스트
- `tests/verify_llvm.py`: 독립 LLVM 인코더와 바이트 비교 (검증 전용)
- `docs/design.md`: 설계와 과제 명세 적용 방식
- `docs/process.md`: 개발 과정, 확인된 문제 및 대응, 오류 처리 검증
- `docs/validation.md`: 실제 수행한 검증 및 남은 검증
- `docs/prompts.md`: AI 사용 기록

## 테스트

```sh
python tests/test_assembler.py ./assembler
# 선택: clang, ld.lld, llvm-objcopy 설치 환경에서만
python tests/verify_llvm.py ./assembler
```

현재 검증 상태: 제공 예제 4개와 실제 명령어 56개를 LLVM 기계어와 비교하여 일치 확인. CPUlator 사용자 실행 결과는 예제 2의 틱 진행 속도 특이사항을 제외하면 정상이라는 보고를 받았다. 상세 내용은 검증 문서를 참조한다.

## 제출 자료 및 검증 상태

- [설계 문서](docs/design.md)
- [개발 과정 및 문제 해결](docs/process.md)
- [검증 결과 및 실행 체크리스트](docs/validation.md)
- [AI 사용 프롬프트](docs/prompts.md)
- [단위 테스트 로그](docs/unit-test-log.txt) / [LLVM 비교 로그](docs/llvm-test-log.txt)

자동화 검증은 2026-12-06 재실행에서도 단위 테스트 10개와 실제 명령어 56개 및 제공 예제 4개의 LLVM 비교를 모두 통과하였다. CPUlator 사용자 실행 보고를 반영하였다. 예제 2의 시간 진행 속도 특이사항은 원인 미확정이며, 영상 링크는 아직 등록되지 않았다.

### 동작 시연 영상

- 예제 2: 반응 속도 측정기 — 영상 링크 등록 예정
- 예제 4: 명령 해석기 — 영상 링크 등록 예정

선택한 두 예제의 실제 영상 링크를 확보한 후 등록한다.
