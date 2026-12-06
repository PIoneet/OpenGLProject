# external — 저장소 안에 들여온 외부 라이브러리

이 폴더는 **DragonGame 이 쓰는 외부 라이브러리의 헤더와 .lib 를 저장소 안에 함께 담아 둔 것**이다.
프로젝트(`DragonGame.vcxproj`)가 **상대 경로**로 이 폴더만 보도록 되어 있으므로,
받는 쪽에서 따로 설치할 것이 없다.

```
external/
  include/GL/      glew.h, wglew.h          -> #include <GL/glew.h>
  include/GLFW/    glfw3.h, glfw3native.h   -> #include <GLFW/glfw3.h>
  include/glm/     GLM 전체                 -> #include <glm/glm.hpp>
  lib/x64/         glew32s.lib, glfw3.lib
```

## 들어 있는 것

| 라이브러리 | 버전 | 라이선스 | 공식 주소 |
|---|---|---|---|
| GLEW (OpenGL Extension Wrangler) | 2.3.0 | Modified BSD / MIT | https://glew.sourceforge.net/ |
| GLFW | 3.5.1 | zlib/libpng | https://www.glfw.org/ |
| GLM (OpenGL Mathematics) | 1.0.3 | MIT (Happy Bunny) | https://github.com/g-truc/glm |

세 라이브러리 모두 **헤더와 미리 빌드된 x64 정적 라이브러리를 그대로 담았을 뿐**,
내용을 고친 곳은 없다.

## 왜 저장소 안에 넣었나

예전에는 이 프로젝트가

- GLEW / GLFW 의 헤더와 lib 를 **Windows SDK 폴더에 손으로 복사**해 두고
  (`C:\Program Files (x86)\Windows Kits\10\...\10.0.26100.0\um\GL\`),
- GLM 은 **vcpkg 의 전역 MSBuild 통합**(`vcpkg integrate install`)으로 끌어 쓰고,
- 실행할 때는 `glew32.dll` 이 시스템에 있어야 했다

는 구성이었다. **작업한 PC 한 대에서만 빌드되는 구성**이고, `.vcxproj` 어디에도
그 경로가 적혀 있지 않아서 다른 PC 에서는 원인을 찾기도 어렵다.

지금은 전부 이 폴더에서 **상대 경로**(`$(ProjectDir)..\external\`)로 찾는다.
clone 하거나 압축을 풀고 솔루션을 여는 것만으로 빌드된다.

## 링크 방식

GLEW 는 **정적 링크**한다 — `glew32s.lib` + `GLEW_STATIC` 전처리기 정의.
`glew32.lib`(동적)로 링크하면 실행할 때 `glew32.dll` 이 옆에 있어야 하는데,
정적으로 묶으면 **exe 하나로 실행된다.**

## 런타임 라이브러리(CRT) 충돌에 대해

`glfw3.lib` 는 `MSVCRT`(/MD)를, `glew32s.lib` 는 `LIBCMT`(/MT)를 요구한다.
**서로 다른 CRT 라서 어떤 설정으로도 둘을 동시에 만족시킬 수 없다** (`LNK4098`).
그래서 `.vcxproj` 의 `IgnoreSpecificDefaultLibraries` 로 그 요구를 무시하게 해
**프로젝트 자신의 CRT 하나만 남긴다.** 힙이 하나만 남으므로 경고를 가리는 것이
아니라 원인을 없애는 쪽이다.
