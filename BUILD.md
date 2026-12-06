# 빌드 방법 — DragonGame (OpenGL 20팀)

> 카메라 연출형 필살기 격투 게임 / 선홍재 · 안세현

**따로 설치할 것이 없다.** 필요한 라이브러리(GLEW, GLFW, GLM)는
`DragonGame/external/` 에 함께 들어 있고, 프로젝트가 **상대 경로**로 그것만 본다.

## 1. 열고 빌드하기

1. `DragonGame/DragonGame.sln` 을 Visual Studio 로 연다.
   - **Visual Studio 2022 / 2026 모두 그대로 열린다.**
   - 2026 에서 "프로젝트를 다시 대상으로 지정" 창이 떠도 **그냥 확인을 누르거나 닫으면 된다.**
     툴셋과 Windows SDK 를 특정 버전에 묶어 두지 않았기 때문에
     (`$(DefaultPlatformToolset)` / `WindowsTargetPlatformVersion = 10.0`)
     설치된 최신 것이 자동으로 쓰인다.
2. 구성은 **`Debug | x64`** 또는 **`Release | x64`**.
   - **x64 전용이다.** 32비트(Win32/x86) 구성은 아예 없애 두었다
     — 32비트용 lib 가 없어서 고르면 반드시 실패하기 때문이다.
3. **F5** (디버깅 시작) 또는 **Ctrl+F5**.

명령줄로 빌드하려면:

```
msbuild DragonGame\DragonGame\DragonGame.vcxproj -p:Configuration=Release -p:Platform=x64
```

## 2. 실행

`F5` 로 실행하면 작업 디렉터리가 알아서 맞는다.

빌드된 exe 를 직접 실행해도 된다 — 빌드 후 **셰이더(`VS.glsl`, `PS.glsl`)를
출력 폴더로 자동 복사**하도록 해 두었다.

```
DragonGame\DragonGame\x64\Release\DragonGame.exe
```

> 셰이더는 실행 중에 **상대 경로**로 읽는다. 그래서 exe 와 `.glsl` 두 개가
> 같은 폴더에 있어야 한다. 자동 복사가 그것을 맞춰 준다.

`glew32.dll` 같은 **DLL 을 따로 챙길 필요가 없다.** GLEW 를 정적 링크했다.

## 3. 조작법

| 키 | 동작 |
|---|---|
| `W` `A` `S` `D` | 이동 |
| `←` `→` | 방향 회전 |
| `Space` | 점프 |
| `J` | 펀치 3단 콤보 (잽 → 스트레이트 → 어퍼컷) |
| `L` | 킥 2단 콤보. 상대가 쓰러져 있으면 **다운 추격타**, `J` 3타 직후면 **피니쉬 블로우** |
| `Left Shift` / `C` | **스웨이(회피)** — 방향키와 같이 누르면 그 방향, 없으면 뒤로 |
| `I` | **큰 휘두르기** (예고가 큰 한 방) |
| `K` | 조건이 맞으면 **필살기**, 아니면 **잡기** |
| `F1` | 히트박스 표시 토글 |
| `F12` | 스크린샷 저장 (`shot_0001.bmp` …) |
| `P` | 초기 상태로 리셋 |
| `Q` / `ESC` | 종료 |

필살기 6종의 발동 조건은 실행 중 화면 오른쪽 위 **색 띠**로 알려 준다
(폰트가 없어서 색으로 구분한다). 자세한 조건표는 `CLAUDE.md` 와 보고서에 있다.

실행 인자 `--shot <파일>` 을 주면 30프레임 뒤 자동으로 화면을 저장하고 종료한다.

## 4. 문제가 생기면

| 증상 | 원인 / 해결 |
|---|---|
| `v143 빌드 도구를 찾을 수 없습니다` | 이 프로젝트에서는 나지 않는다. 났다면 구성이 `x64` 인지 확인 |
| `GL/glew.h 를 열 수 없습니다` | `DragonGame/external/` 폴더가 같이 왔는지 확인 (압축을 풀 때 빠지기 쉽다) |
| 실행하자마자 종료 + 셰이더 오류 | exe 와 같은 폴더에 `VS.glsl` / `PS.glsl` 이 있는지 확인 |
| 링크 오류 `glew32s.lib 없음` | 같은 이유. `external/lib/x64/` 에 두 개의 `.lib` 가 있어야 한다 |

## 5. 환경

- OpenGL **3.3 Core Profile**
- 확인한 환경: Visual Studio 2022 (v143), Windows 11, x64 — Debug / Release 둘 다 **경고 없이** 빌드
- 외부 라이브러리 출처와 버전: `DragonGame/external/README.md`
