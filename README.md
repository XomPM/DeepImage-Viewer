# DeepImage Viewer

빠르고 가벼운 Windows용 **이미지 + 3D 뷰어** · A fast, lightweight **image + 3D viewer** for Windows

Made by **DMIND** · dmind114@gmail.com

![3D 노트 — 면·엣지·꼭짓점에 화살표와 설명](docs/screenshots/notes3d.png)
![3D 거리 측정](docs/screenshots/measure3d.png)
![두 이미지 비교](docs/screenshots/compare.png)
![표시하기 — 펜·도형·모자이크·색상 추출](docs/screenshots/markup.png)

[Microsoft Store에서 받기](https://apps.microsoft.com/detail/9NGVFW0BKS97)

## 다운로드 · Download

[Releases](../../releases/latest) 페이지에서 PC에 맞는 파일을 받으세요.

| 파일 | 대상 |
|---|---|
| `DeepImage-Viewer-1.0.16-Setup-x64.exe` | 일반 Windows PC (Intel / AMD) |
| `DeepImage-Viewer-1.0.16-Setup-arm64.exe` | ARM 기반 Windows PC (Snapdragon 등) |
| `DeepImage-Viewer-1.0.16-Portable-*.zip` | 설치 없이 실행 (탐색기 썸네일 제외) |

설치는 현재 사용자 계정에만 진행되어 관리자 권한이 필요 없습니다. Windows 10 / 11.

## 기능 · Features

- **이미지:** JPG, PNG, GIF(애니메이션), WebP, HEIC, AVIF, TIFF, BMP, SVG, PSD, TGA, RAW 등
- **3D:** STL, 3MF, OBJ, PLY, glTF/GLB, FBX, STEP/STP, IGES/IGS, BREP, DAE, 3DS, AMF
- **G-code:** 슬라이서가 넣은 미리보기 이미지 표시 (.gcode / .gco / .bgcode — PNG·JPG·QOI)
- **압축 파일:** ZIP · CBZ · TAR · CBT를 폴더처럼 보기, PgUp/PgDn 폴더 이동
- **보기:** 전체 보기 · 화면 꽉 차게(몰입) · 폭 맞춤 · 높이 맞춤 · 1:1, 두 이미지 비교, 슬라이드쇼(F5), 색상 추출(I)
- **편집 (E):** 모든 도구를 왼쪽 세로 막대 하나에. 실행 취소·다시 실행이 표시와 픽셀 편집을 함께 되돌림
- **선택 영역:** 사각형·원·올가미, 브러시, 빠른 선택·마술봉·AI 개체 선택 → 채우기, 투명, 색 보정, 복사, 조각으로 옮기기, 자르기
- **AI로 수정 (G):** 고른 곳을 글로 설명해 바꾸기 (본인의 구글 AI API 키 필요, 요금은 구글이 청구)
- **그리기:** 펜, 형광펜, 직선, 화살표, 사각형, 원, 모자이크, 마스크, **노트**(화살표 + 글·사진, 글자·상자 크기), 선택·이동·크기 조절
- **붙여넣기 (Ctrl+V):** 클립보드 그림을 지금 그림 안에(옮기기·크기 조절) 또는 새 그림으로
- **픽셀 편집:** 자르기, 크기 조절, 밝기·대비·색 보정, 회전·반전, **AI 배경 제거**(PC 안에서 처리, 브러시·물체 선택·영역 다시 인식·배경 단색/흐림), 다른 형식으로 저장
- **마크 지우기 (J):** 사진 구석의 별 모양 AI 마크를 찾거나 브러시로 칠한 곳을 주변 무늬로 채우기
- **숨은 정보 없이 저장:** EXIF·XMP·AI 프롬프트·C2PA 제거 (픽셀 속 워터마크는 제거하지 않음)
- **끌어다 놓기:** 하단 썸네일을 웹 페이지·메일·폴더로 끌어서 파일 넣기
- **파일 관리:** 휴지통으로 보내기(Delete), 이름 바꾸기(F2), 오른쪽 클릭 메뉴(파일 복사, 다른 프로그램으로 열기)
- **기능 소개 (F1):** 설치·업데이트 뒤 한 번 자동으로 표시
- **3D 도구:** 단면 보기(X), 거리 측정(D), 3D 비교(V), **3D 노트**(N, 회전해도 정면 유지), **화면 캡처**(C → 모델 옆에 저장하고 새 창에서 표시하기)
- **업데이트 알림:** 새 버전이 나오면 알림 + 버튼 한 번으로 설치
- **정보:** EXIF·촬영 정보, 히스토그램
- **탐색기 썸네일:** 3D 파일과 일부 이미지 형식
- OS 테마(라이트/다크)와 강조색 연동, 한국어 / English
- 3D 보기의 **3D프린팅** 버튼, 이미지 보기의 **UV프린팅** 버튼 → 3DMIND 제작 요청서

## 탐색기 썸네일이 안 보일 때 · Thumbnail troubleshooting

[docs/thumbnail-help/THUMBNAIL-HELP.md](docs/thumbnail-help/THUMBNAIL-HELP.md) 를 참고하세요. 설치 폴더의 `Help\ThumbnailFix.cmd` (또는 릴리스의 `DeepImage-Thumbnail-Help.zip`)로 진단과 썸네일 캐시 비우기를 한 번에 할 수 있습니다. 앱의 **설정 → 썸네일 문제 해결** 버튼으로도 열 수 있습니다.

## 단축키 · Shortcuts

| 키 | 기능 |
|---|---|
| ← → / Space | 이전 / 다음 이미지 |
| + − / 휠 | 확대 / 축소 |
| 0 / 1 | 전체 보기 / 실제 크기 |
| Tab | 정보 패널 |
| E | 편집 |
| S / Q / W (편집) | 사각형·원·올가미 선택 / 선택 브러시 / 빠른 선택·마술봉·개체 |
| Ctrl+A / Ctrl+D / Ctrl+Shift+I | 전체 선택 / 해제 / 반전 |
| G | AI로 수정 |
| N | 노트 (이미지: 편집의 노트 도구, 3D: 노트 모드) · Shift+N 숨기기 |
| Ctrl+V | 클립보드 그림 붙여넣기 |
| B | AI 배경 제거 |
| J | 마크 지우기 |
| F1 | 기능 소개 |
| F2 / Delete | 이름 바꾸기 / 휴지통으로 보내기 |
| I / F5 / P | 색상 추출 / 슬라이드쇼 / 메뉴 고정 |
| X / D / C (3D) | 단면 / 거리 측정 / 화면 캡처 |
| F | 형광펜 |
| R | 크기 조절 |
| M | 색 보정 |
| C | 자르기 |
| V | 두 이미지 비교 |
| Ctrl+R / Ctrl+Shift+R | 회전 |
| F11 | 전체 화면 |
| Esc | 작업 취소, 없으면 창 최소화 |

## 빌드 · Building

Windows 전용 API(Win32, Direct2D, Direct3D 11, WIC, DirectWrite)로 작성된 C++20 프로젝트입니다.
Linux에서 [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)로 x64 / ARM64 를 교차 빌드합니다.

필요한 정적 라이브러리: OpenCASCADE 7.9 (STEP/IGES), Assimp 6.0.

```sh
export LLVM_MINGW=/path/to/llvm-mingw
cmake -B build/x64   -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/x86_64.cmake  -DCMAKE_BUILD_TYPE=Release -DDEPS=/path/to/deps/x86_64
cmake -B build/arm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64.cmake -DCMAKE_BUILD_TYPE=Release -DDEPS=/path/to/deps/aarch64
ninja -C build/x64 && ninja -C build/arm64
python3 package.py        # dist/ 에 설치 파일과 포터블 zip 생성
```

## 라이선스 · License

MIT © DMIND. 포함된 서드파티 구성요소(OpenCASCADE LGPL-2.1 + 예외, Assimp BSD, miniz MIT, Pretendard OFL, Lucide ISC)의 고지는 [licenses/](licenses/) 를 참고하세요.
