# 편의점 체인 데이터베이스

편의점 체인의 매장, 상품, 고객, 거래, 재고, 공급 데이터를 담는 MySQL 데이터베이스를 설계하고, 운영에 필요한 질문 7가지를 C++ 프로그램에서 조회하도록 만든 데이터베이스 수업 프로젝트입니다.

## 설계

| ER 다이어그램 | 논리 스키마 |
|---|---|
| ![ER 다이어그램](docs/erd.png) | ![논리 스키마](docs/logical_schema.png) |

| 테이블 | 내용 | 기본 키 |
|---|---|---|
| Store | 매장 (24시간 여부, 영업시간, 가맹점과 직영점 구분) | store_id |
| Customer | 고객 (멤버십 번호는 선택) | customer_id |
| Sales_Transaction | 거래 (매장, 고객, 시각, 결제 수단, 총액) | transaction_id |
| Transaction_Item | 거래 품목 (수량, 거래 당시 가격) | transaction_id, upc |
| Product | 상품 (브랜드, 분류, 현재 가격) | upc |
| Inventory | 매장별 재고 (재주문 기준과 수량) | store_id, upc |
| Vendor | 공급 업체 | vendor_id |
| Supplies | 공급 이력 (수량, 공급 가격, 공급 시각) | vendor_id, upc, supply_datetime |

## 설계에서 신경 쓴 점

- **거래 당시 가격을 따로 저장했습니다.** `Transaction_Item.unit_price`에 판매 시점의 가격을 남겨, 상품 가격이 바뀌어도 과거 매출이 달라지지 않습니다. 샘플 데이터에서 거래 1002의 Samyang Ramen은 4,500원에 팔렸고, 현재 가격은 3,200원입니다.
- **공급 이력을 모두 남깁니다.** `Supplies`의 기본 키에 공급 시각을 넣어, 같은 업체가 같은 상품을 여러 번 공급해도 기록이 덮어써지지 않습니다.
- **규칙은 CHECK 제약으로 막았습니다.** 24시간 매장은 영업시간을 비워 두고, 그렇지 않은 매장은 시작과 종료 시각이 모두 있어야 합니다. 수량과 가격도 음수가 될 수 없습니다.
- **BCNF를 확인했습니다.** 모든 테이블에서 자명하지 않은 함수 종속성의 왼쪽이 슈퍼키임을 확인해, 분해 없이 BCNF를 만족합니다.

## 질문 7가지

| 번호 | 질문 | 쓰인 SQL |
|---|---|---|
| 1 | 특정 상품(UPC, 이름, 브랜드)을 가진 매장과 재고 | JOIN, LIKE |
| 2 | 매장별 최근 한 달 판매량 1위 상품 | CTE, RANK() |
| 3 | 이번 분기 매출 1위 매장 | CTE, 기간 조건, RANK() |
| 4 | 가장 많은 상품을 공급하는 업체와 그 상품들의 총 판매량 | CTE, COUNT(DISTINCT), RANK() |
| 5 | 재주문 기준 아래로 떨어진 매장별 재고 | JOIN, 비교 조건 |
| 6 | 멤버십 고객이 특정 상품과 함께 산 상품 상위 3개 | 셀프 조인, COUNT(DISTINCT) |
| 7 | 가맹점과 직영점에서 상품 종류가 가장 많은 매장 비교 | CTE, RANK() |

- **사용자 입력은 prepared statement로 넘깁니다.** 1번과 6번의 입력값을 SQL 문자열에 붙이지 않아 SQL 인젝션을 막습니다.
- **공동 1위를 모두 보여 줍니다.** `RANK()`를 써서 판매량이나 매출이 같은 항목이 있으면 함께 출력합니다.
- **기간 조건은 기준일로 계산합니다.** 샘플 데이터가 2025년 1월부터 6월까지라 오늘 날짜를 기준으로 하면 결과가 비게 됩니다. 그래서 데이터의 마지막 거래일을 기준일로 쓰고, `BASE_DATE` 환경 변수로 바꿀 수 있습니다.

## 데이터 검증

`sql/validation.sql`에 데이터가 맞는지 확인하는 쿼리를 두었습니다.

1. 거래 총액과 품목별 (수량 × 거래 당시 가격)의 합이 다른 거래 (결과가 비어 있어야 정상)
2. 품목이 하나도 없는 거래 (결과가 비어 있어야 정상)
3. 거래 당시 가격과 현재 가격이 다른 품목 (참고용)

## 실행 방법

### 1. 데이터베이스 준비 (Docker)

```bash
cp .env.example .env      # 비밀번호를 바꿔 주세요
docker compose up -d      # 처음 실행할 때 schema.sql과 sample_data.sql이 들어갑니다
```

Docker 없이 쓰던 MySQL 서버가 있다면 직접 넣어도 됩니다.

```bash
mysql -u <사용자> -p store < sql/schema.sql
mysql -u <사용자> -p store < sql/sample_data.sql
```

### 2. 빌드

```bash
make
# mysql_config가 PATH에 없다면 위치를 지정합니다. 예:
#   make MYSQL_CONFIG=/opt/homebrew/opt/mysql-client/bin/mysql_config
#   make MYSQL_CONFIG=/usr/local/mysql/bin/mysql_config
```

### 3. 실행

```bash
set -a; . ./.env; set +a
./store_cli
```

```
기간 조건의 기준일:
base_date
----------
2025-06-06
(1행)

---------- 질문 선택 ----------
  1. 특정 상품(UPC, 이름, 브랜드)을 가진 매장과 재고
  2. 매장별 최근 한 달 판매량 1위 상품
  ...
  0. 종료
선택: 4

[4] 가장 많은 상품을 공급하는 업체와 그 상품들의 총 판매량
vendor_id  vendor_name     product_count  total_units_sold
---------  --------------  -------------  ----------------
202        CJ CheilJedang  3              12
(1행)
```

## 폴더 구조

```
sql/
  schema.sql        테이블 8개와 제약 조건
  sample_data.sql   샘플 데이터 (가상의 값)
  validation.sql    데이터 검증 쿼리
src/
  main.cpp          질문 7가지를 실행하는 CLI 프로그램 (MySQL C API)
docs/               ER 다이어그램, 논리 스키마
docker-compose.yml  MySQL 8.0
.env.example        접속 정보 예시
```
