// 편의점 체인 데이터베이스 조회 프로그램
// 메뉴에서 질문을 고르면 MySQL에 질의하고 결과를 표로 출력한다.
//
// 접속 정보는 환경 변수에서 읽는다 (README 참고).
// 사용자 입력은 SQL 문자열에 붙이지 않고 prepared statement의 ? 자리로 넘긴다.

#include <mysql.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <memory>
#include <regex>
#include <string>
#include <vector>

namespace {

struct Query {
    const char* title;   // 메뉴에 보이는 질문
    const char* prompt;  // 입력이 필요하면 안내 문구, 필요 없으면 nullptr
    int input_slots;     // SQL에서 사용자 입력이 들어가는 ? 개수
    const char* sql;
};

// 기간 조건은 오늘 날짜(CURDATE) 대신 기준일(@base_date)을 쓴다.
// 기준일은 실행할 때 정한다: BASE_DATE 환경 변수, 없으면 데이터의 마지막 거래일.
const Query QUERIES[] = {
    {"특정 상품(UPC, 이름, 브랜드)을 가진 매장과 재고",
     "UPC, 상품 이름 또는 브랜드를 입력하세요: ", 3,
     R"(
SELECT s.store_id, s.name AS store_name, p.upc, p.name AS product_name, p.brand, i.inventory_qty
FROM Inventory i
JOIN Store s ON i.store_id = s.store_id
JOIN Product p ON i.upc = p.upc
WHERE p.upc = ?
   OR p.name LIKE CONCAT('%', ?, '%')
   OR p.brand LIKE CONCAT('%', ?, '%')
ORDER BY s.store_id, p.upc
)"},

    {"매장별 최근 한 달 판매량 1위 상품", nullptr, 0,
     R"(
WITH Monthly_Sales AS (
    SELECT st.store_id, ti.upc, SUM(ti.quantity) AS total_quantity
    FROM Sales_Transaction st
    JOIN Transaction_Item ti ON st.transaction_id = ti.transaction_id
    WHERE st.datetime >= DATE_SUB(@base_date, INTERVAL 1 MONTH)
      AND st.datetime < DATE_ADD(@base_date, INTERVAL 1 DAY)
    GROUP BY st.store_id, ti.upc
),
Ranked_Sales AS (
    SELECT store_id, upc, total_quantity,
           RANK() OVER (PARTITION BY store_id ORDER BY total_quantity DESC) AS rnk
    FROM Monthly_Sales
)
SELECT rs.store_id, s.name AS store_name, rs.upc, p.name AS product_name, rs.total_quantity
FROM Ranked_Sales rs
JOIN Store s ON rs.store_id = s.store_id
JOIN Product p ON rs.upc = p.upc
WHERE rs.rnk = 1
ORDER BY rs.store_id, rs.upc
)"},

    {"이번 분기 매출 1위 매장", nullptr, 0,
     R"(
WITH Quarter_Range AS (
    SELECT MAKEDATE(YEAR(@base_date), 1) + INTERVAL (QUARTER(@base_date) - 1) QUARTER AS start_date,
           DATE_ADD(@base_date, INTERVAL 1 DAY) AS end_date
),
Quarterly_Revenue AS (
    SELECT st.store_id, s.name AS store_name, SUM(st.total_amount) AS total_revenue
    FROM Sales_Transaction st
    JOIN Store s ON st.store_id = s.store_id
    JOIN Quarter_Range q ON st.datetime >= q.start_date AND st.datetime < q.end_date
    GROUP BY st.store_id, s.name
),
Ranked AS (
    SELECT store_id, store_name, total_revenue,
           RANK() OVER (ORDER BY total_revenue DESC) AS rnk
    FROM Quarterly_Revenue
)
SELECT store_id, store_name, total_revenue
FROM Ranked
WHERE rnk = 1
ORDER BY store_id
)"},

    {"가장 많은 상품을 공급하는 업체와 그 상품들의 총 판매량", nullptr, 0,
     R"(
WITH Vendor_Products AS (
    -- 같은 상품을 여러 번 공급한 이력은 한 번만 센다.
    SELECT DISTINCT vendor_id, upc
    FROM Supplies
),
Vendor_Rank AS (
    SELECT vendor_id, COUNT(*) AS product_count,
           RANK() OVER (ORDER BY COUNT(*) DESC) AS rnk
    FROM Vendor_Products
    GROUP BY vendor_id
),
Units_Sold AS (
    SELECT upc, SUM(quantity) AS units_sold
    FROM Transaction_Item
    GROUP BY upc
)
SELECT v.vendor_id, v.name AS vendor_name, vr.product_count,
       COALESCE(SUM(u.units_sold), 0) AS total_units_sold
FROM Vendor_Rank vr
JOIN Vendor v ON vr.vendor_id = v.vendor_id
JOIN Vendor_Products vp ON vr.vendor_id = vp.vendor_id
LEFT JOIN Units_Sold u ON vp.upc = u.upc
WHERE vr.rnk = 1
GROUP BY v.vendor_id, v.name, vr.product_count
ORDER BY v.vendor_id
)"},

    {"재주문 기준 아래로 떨어진 매장별 재고", nullptr, 0,
     R"(
SELECT i.store_id, s.name AS store_name, i.upc, p.name AS product_name,
       i.inventory_qty, i.reorder_threshold, i.reorder_qty
FROM Inventory i
JOIN Store s ON i.store_id = s.store_id
JOIN Product p ON i.upc = p.upc
WHERE i.inventory_qty < i.reorder_threshold
ORDER BY i.store_id, i.upc
)"},

    {"멤버십 고객이 특정 상품과 함께 산 상품 상위 3개",
     "기준 상품 이름을 입력하세요 (예: Americano): ", 1,
     R"(
SELECT p2.name AS product_name,
       COUNT(DISTINCT t.transaction_id) AS co_purchase_count
FROM Sales_Transaction t
JOIN Customer c ON t.customer_id = c.customer_id
JOIN Transaction_Item ti1 ON t.transaction_id = ti1.transaction_id
JOIN Product p1 ON ti1.upc = p1.upc
JOIN Transaction_Item ti2 ON t.transaction_id = ti2.transaction_id
JOIN Product p2 ON ti2.upc = p2.upc
WHERE c.loyalty_id IS NOT NULL
  AND p1.name LIKE CONCAT('%', ?, '%')
  AND ti1.upc <> ti2.upc
GROUP BY p2.name
ORDER BY co_purchase_count DESC, p2.name
LIMIT 3
)"},

    {"가맹점과 직영점에서 상품 종류가 가장 많은 매장 비교", nullptr, 0,
     R"(
WITH Product_Counts AS (
    SELECT s.store_id, s.name AS store_name, s.ownership_type,
           COUNT(DISTINCT i.upc) AS product_variety
    FROM Store s
    JOIN Inventory i ON s.store_id = i.store_id
    GROUP BY s.store_id, s.name, s.ownership_type
),
Ranked AS (
    SELECT store_id, store_name, ownership_type, product_variety,
           RANK() OVER (PARTITION BY ownership_type ORDER BY product_variety DESC) AS rnk
    FROM Product_Counts
)
SELECT ownership_type, store_id, store_name, product_variety
FROM Ranked
WHERE rnk = 1
ORDER BY ownership_type = 'corporate', store_id
)"},
};

constexpr int NUM_QUERIES = sizeof(QUERIES) / sizeof(QUERIES[0]);

std::string env_or(const char* name, const char* fallback) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? std::string(v) : std::string(fallback);
}

std::string trim(const std::string& s) {
    const size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    const size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

void print_table(const std::vector<std::string>& header,
                 const std::vector<std::vector<std::string>>& rows) {
    if (header.empty()) return;
    std::vector<size_t> width(header.size());
    for (size_t c = 0; c < header.size(); ++c) width[c] = header[c].size();
    for (const auto& row : rows) {
        for (size_t c = 0; c < row.size(); ++c) width[c] = std::max(width[c], row[c].size());
    }

    auto print_row = [&](const std::vector<std::string>& cells) {
        for (size_t c = 0; c < cells.size(); ++c) {
            std::cout << (c == 0 ? "" : "  ") << cells[c]
                      << std::string(width[c] - cells[c].size(), ' ');
        }
        std::cout << "\n";
    };

    print_row(header);
    for (size_t c = 0; c < header.size(); ++c) {
        std::cout << (c == 0 ? "" : "  ") << std::string(width[c], '-');
    }
    std::cout << "\n";
    for (const auto& row : rows) print_row(row);
    std::cout << "(" << rows.size() << "행)\n";
}

// SQL을 prepared statement로 실행하고 결과를 표로 출력한다.
// params의 값은 SQL의 ? 자리에 순서대로 들어간다.
bool run_query(MYSQL* conn, const std::string& sql, const std::vector<std::string>& params,
               bool print_result = true) {
    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (stmt == nullptr) {
        std::cerr << "mysql_stmt_init 실패\n";
        return false;
    }

    auto fail = [&](const char* step) {
        std::cerr << step << " 실패: " << mysql_stmt_error(stmt) << "\n";
        mysql_stmt_close(stmt);
        return false;
    };

    if (mysql_stmt_prepare(stmt, sql.c_str(), sql.size()) != 0) return fail("질의 준비");

    // 입력값 연결
    std::vector<MYSQL_BIND> in(params.size());
    std::vector<unsigned long> in_len(params.size());
    std::memset(in.data(), 0, sizeof(MYSQL_BIND) * in.size());
    for (size_t i = 0; i < params.size(); ++i) {
        in_len[i] = params[i].size();
        in[i].buffer_type = MYSQL_TYPE_STRING;
        in[i].buffer = const_cast<char*>(params[i].data());
        in[i].buffer_length = in_len[i];
        in[i].length = &in_len[i];
    }
    if (!in.empty() && mysql_stmt_bind_param(stmt, in.data()) != 0) return fail("입력값 연결");
    if (mysql_stmt_execute(stmt) != 0) return fail("질의 실행");

    MYSQL_RES* meta = mysql_stmt_result_metadata(stmt);
    if (meta == nullptr) {  // SET처럼 결과가 없는 문장
        mysql_stmt_close(stmt);
        return true;
    }

    // 결과를 모두 받아 두고, 열마다 가장 긴 값의 길이를 구한다.
    bool update_max_length = true;
    mysql_stmt_attr_set(stmt, STMT_ATTR_UPDATE_MAX_LENGTH, &update_max_length);
    if (mysql_stmt_store_result(stmt) != 0) {
        mysql_free_result(meta);
        return fail("결과 받기");
    }

    const unsigned int num_fields = mysql_num_fields(meta);
    MYSQL_FIELD* fields = mysql_fetch_fields(meta);

    // 모든 열을 문자열로 받는다.
    std::vector<std::vector<char>> buf(num_fields);
    std::vector<unsigned long> out_len(num_fields);
    std::unique_ptr<bool[]> is_null(new bool[num_fields]());
    std::vector<MYSQL_BIND> out(num_fields);
    std::memset(out.data(), 0, sizeof(MYSQL_BIND) * out.size());
    std::vector<std::string> header;
    for (unsigned int c = 0; c < num_fields; ++c) {
        header.emplace_back(fields[c].name);
        buf[c].resize(std::max<unsigned long>(fields[c].max_length, 64) + 1);
        out[c].buffer_type = MYSQL_TYPE_STRING;
        out[c].buffer = buf[c].data();
        out[c].buffer_length = buf[c].size();
        out[c].length = &out_len[c];
        out[c].is_null = &is_null[c];
    }
    if (mysql_stmt_bind_result(stmt, out.data()) != 0) {
        mysql_free_result(meta);
        return fail("결과 연결");
    }

    std::vector<std::vector<std::string>> rows;
    int rc;
    while ((rc = mysql_stmt_fetch(stmt)) == 0 || rc == MYSQL_DATA_TRUNCATED) {
        std::vector<std::string> row;
        for (unsigned int c = 0; c < num_fields; ++c) {
            if (is_null[c]) {
                row.emplace_back("NULL");
            } else {
                const unsigned long n = std::min<unsigned long>(out_len[c], buf[c].size() - 1);
                row.emplace_back(buf[c].data(), n);
            }
        }
        rows.push_back(std::move(row));
    }

    mysql_free_result(meta);
    mysql_stmt_close(stmt);
    if (print_result) print_table(header, rows);
    return true;
}

// 기준일을 정한다. BASE_DATE(YYYY-MM-DD)가 있으면 그 날, 없으면 마지막 거래일.
bool set_base_date(MYSQL* conn) {
    const std::string base = env_or("BASE_DATE", "");
    if (!base.empty()) {
        if (!std::regex_match(base, std::regex(R"(\d{4}-\d{2}-\d{2})"))) {
            std::cerr << "BASE_DATE는 YYYY-MM-DD 형식이어야 합니다: " << base << "\n";
            return false;
        }
        return run_query(conn, "SET @base_date = DATE(?)", {base}, false);
    }
    return run_query(conn, "SET @base_date = (SELECT DATE(MAX(datetime)) FROM Sales_Transaction)",
                     {}, false);
}

void print_menu() {
    std::cout << "\n---------- 질문 선택 ----------\n";
    for (int i = 0; i < NUM_QUERIES; ++i) {
        std::cout << "  " << (i + 1) << ". " << QUERIES[i].title << "\n";
    }
    std::cout << "  0. 종료\n선택: ";
}

}  // namespace

int main() {
    const std::string host = env_or("MYSQL_HOST", "127.0.0.1");
    const unsigned port = static_cast<unsigned>(std::atoi(env_or("MYSQL_PORT", "3308").c_str()));
    const std::string user = env_or("MYSQL_USER", "");
    const std::string password = env_or("MYSQL_PASSWORD", "");
    const std::string database = env_or("MYSQL_DATABASE", "store");
    if (user.empty() || password.empty()) {
        std::cerr << "MYSQL_USER와 MYSQL_PASSWORD 환경 변수가 필요합니다. README의 실행 방법을 참고하세요.\n";
        return 1;
    }

    MYSQL* conn = mysql_init(nullptr);
    if (conn == nullptr) {
        std::cerr << "mysql_init 실패\n";
        return 1;
    }
    if (mysql_real_connect(conn, host.c_str(), user.c_str(), password.c_str(), database.c_str(),
                           port, nullptr, 0) == nullptr) {
        std::cerr << "MySQL 연결 실패: " << mysql_error(conn) << "\n";
        mysql_close(conn);
        return 1;
    }
    mysql_set_character_set(conn, "utf8mb4");

    if (!set_base_date(conn)) {
        mysql_close(conn);
        return 1;
    }
    std::cout << "기간 조건의 기준일:\n";
    run_query(conn, "SELECT @base_date AS base_date", {});

    std::string line;
    while (true) {
        print_menu();
        if (!std::getline(std::cin, line)) break;
        line = trim(line);
        if (line == "0") break;

        int choice = 0;
        try {
            choice = std::stoi(line);
        } catch (...) {
            choice = 0;
        }
        if (choice < 1 || choice > NUM_QUERIES) {
            std::cout << "1부터 " << NUM_QUERIES << " 사이의 번호를 입력하세요.\n";
            continue;
        }

        const Query& q = QUERIES[choice - 1];
        std::cout << "\n[" << choice << "] " << q.title << "\n";

        std::vector<std::string> params;
        if (q.prompt != nullptr) {
            std::cout << q.prompt;
            std::string input;
            if (!std::getline(std::cin, input)) break;
            input = trim(input);
            if (input.empty()) {
                std::cout << "입력이 비어 있습니다.\n";
                continue;
            }
            params.assign(q.input_slots, input);
        }
        run_query(conn, q.sql, params);
    }

    mysql_close(conn);
    return 0;
}
