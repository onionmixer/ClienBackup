# ClienBackup

Qt5 기반 데스크톱 백업 도구입니다.
Clien 로그인 사용자의 `park` 게시글과 해당 글의 댓글 thread를 로컬에 백업하고 열람합니다.

## 요구 사항

Ubuntu 22.04 기준 예시:

```bash
sudo apt update
sudo apt install build-essential cmake qtbase5-dev qtbase5-dev-tools qt5-qmake qtchooser qtwebengine5-dev
```

기준 런타임은 Qt 5.15 계열입니다.

## 빌드 / 실행 / 테스트

```bash
cmake -S . -B build
cmake --build build -j4
./build/clien_backup
ctest --test-dir build --output-on-failure
```

## 프로그램 사용 순서

### 1. 처음 실행 전 확인

1. `설정` 탭에서 `백업 루트` 경로를 먼저 확인합니다.
2. 필요하면 `WebEngine 프로필`, `쿠키 export`, `rate limit`, `요청 timeout` 값을 조정합니다.
3. 기본값으로 시작해도 되며, 장시간 운영 전에는 너무 공격적인 값으로 바꾸지 않는 편이 안전합니다.

### 2. 로그인 상태 확보

1. `로그인` 탭으로 이동합니다.
2. 프로그램 안의 로그인 화면에서 Clien 로그인을 직접 완료합니다.
3. 이메일 인증, OTP, captcha/altcha 가 나오면 프로그램이 우회하지 않으므로 직접 처리합니다.
4. 로그인 후 세션 상태가 정상인지 확인합니다.

### 3. 백업 대상 분석

1. `백업 실행` 탭으로 이동합니다.
2. 먼저 `내 park 데이터 분석`을 실행합니다.
3. 이 단계에서 내 `park` 게시글 목록과 이후 백업 queue 의 기준이 만들어집니다.
4. 분석이 끝나면 discovered / queued / done / failed 수치를 확인합니다.

### 4. 백업 시작

상황에 따라 아래 중 하나를 사용합니다.

1. `전체 백업 시작`
   - 처음부터 전체 백업을 시작할 때 사용합니다.
2. `Pending 백업 시작`
   - 현재 `queued`, `retry_wait`, `partial` 등 미완료 상태만 이어서 처리할 때 사용합니다.
3. `failed 재시도`
   - `failed` 항목 중 수동 재시도 허용 정책에 맞는 항목만 다시 `queued`로 돌려 실행합니다.

실행 중에는 `백업 실행` 탭에서 진행률, 현재 단계, 큐 상태, 최근 작업을 확인합니다.

### 5. 중단과 재개

1. 실행 중 중단이 필요하면 `중단` 버튼을 사용합니다.
2. 프로그램은 자동 재개하지 않습니다.
3. 다시 이어서 하려면 사용자가 직접 `백업 재개`를 눌러야 합니다.
4. 실패 항목만 다시 시도하려면 `failed 재시도`를 사용합니다.

### 6. 백업 검증

1. `백업 실행` 탭에서 `백업 검증`을 실행할 수 있습니다.
2. 검증은 job 상태, revision 저장, JSON / HTML / asset 누락 여부를 점검합니다.
3. 검증 결과를 바탕으로 다시 `백업 재개` 또는 `failed 재시도`를 사용할 수 있습니다.

### 7. 백업 내용 열람

1. `백업 탐색` 탭에서 좌측 article 목록을 선택합니다.
2. 우측에서 글 메타데이터와 본문 preview 를 확인합니다.
3. 같은 글에 연결된 댓글 thread 는 우측 하단 comment table 에 표시됩니다.
4. comment row 를 더블클릭하면 modal 로 댓글 상세를 볼 수 있습니다.
5. comment JSON / HTML / 로컬 폴더 / 원본 경로도 상세에서 확인할 수 있습니다.

### 8. 로그와 상태 확인

1. `로그/상태` 탭에서 요청 로그, 오류 로그, 세션 상태를 확인합니다.
2. 브라우저 진단 메시지는 `참고`와 `이상`을 구분해서 봐야 합니다.
3. `failed`, `retry_wait`, `session recovery required` 같은 상태가 보이면 그 시점의 로그를 같이 확인하는 편이 좋습니다.

## 기본 사용 흐름

1. `설정`에서 백업 경로와 실행 정책을 확인합니다.
2. `로그인`에서 세션을 확보합니다.
3. `백업 실행`에서 `내 park 데이터 분석` 후 백업을 시작합니다.
4. 필요 시 `중단`, `백업 재개`, `failed 재시도`, `백업 검증`을 사용합니다.
5. `백업 탐색`에서 article 과 댓글 thread 를 열람합니다.
6. `로그/상태`에서 오류와 세션 상태를 점검합니다.

## 실행 시 NSS 경고

다음 로그는 QtWebEngine(Chromium) 환경에서 단독 발생 시 보통 참고 수준입니다.

- `After loading Root Certs, loaded==false: NSS error code: -8018`

로그인 실패나 HTTPS 실패가 함께 보일 때만 이상으로 판단합니다.

```bash
sudo apt install -y libnss3 libnss3-tools ca-certificates
mkdir -p ~/.pki/nssdb
certutil -d sql:$HOME/.pki/nssdb -N --empty-password
certutil -d sql:$HOME/.pki/nssdb -L
```

## 문서 안내

- `README.md`: 빠른 시작과 실행 기준
- `PLAN_DEV.md`: 설계, 알고리즘, 검증, 현재 구현 상태와 남은 작업의 단일 기준
