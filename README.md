# ClienBackup

Qt5 기반 데스크톱 백업 도구입니다.
Clien 로그인 사용자의 `park` 게시글과 해당 글의 댓글 thread를 로컬에 백업/열람합니다.

## 빠른 시작

### 요구 사항

Ubuntu 22.04 기준 예시:

```bash
sudo apt update
sudo apt install build-essential cmake qtbase5-dev qtbase5-dev-tools qt5-qmake qtchooser qtwebengine5-dev
```

Qt 5.15 계열을 전제로 합니다.

### 빌드 / 실행 / 테스트

```bash
cmake -S . -B build
cmake --build build -j4
./build/clien_backup
ctest --test-dir build --output-on-failure
```

## 기본 사용 흐름

1. `설정` 탭에서 백업 루트/계정/rate limit 확인
2. `로그인` 탭에서 Clien 로그인
3. `백업 실행` 탭에서 `내 park 데이터 분석` 후 `전체 백업 시작` 또는 `Pending 백업 시작`
4. 필요 시 `백업 검증` 후 `백업 재개`
5. `백업 탐색`/`로그·상태` 탭에서 결과 및 상태 확인

## 실행 시 NSS 경고

다음 로그는 QtWebEngine(Chromium) 환경에서 단독 발생 시 보통 참고 수준입니다.

- `After loading Root Certs, loaded==false: NSS error code: -8018`

로그인 실패/HTTPS 실패가 동반될 때만 이상으로 분류하고 환경 조치를 진행합니다.

```bash
sudo apt install -y libnss3 libnss3-tools ca-certificates
mkdir -p ~/.pki/nssdb
certutil -d sql:$HOME/.pki/nssdb -N --empty-password
certutil -d sql:$HOME/.pki/nssdb -L
```

## 문서 안내

설계/알고리즘/검증/리팩토링 기준 문서는 [PLAN_DEV.md](./PLAN_DEV.md) 를 사용합니다.
