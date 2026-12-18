-- 편의점 체인 데이터베이스 스키마 (MySQL 8.0)
-- 테이블 8개: Store, Customer, Sales_Transaction, Product, Vendor, Transaction_Item, Inventory, Supplies

-- 다시 실행할 수 있도록 참조하는 테이블부터 지운다.
DROP TABLE IF EXISTS Supplies;
DROP TABLE IF EXISTS Inventory;
DROP TABLE IF EXISTS Transaction_Item;
DROP TABLE IF EXISTS Sales_Transaction;
DROP TABLE IF EXISTS Vendor;
DROP TABLE IF EXISTS Product;
DROP TABLE IF EXISTS Customer;
DROP TABLE IF EXISTS Store;

CREATE TABLE Store (
    store_id INT NOT NULL,
    name VARCHAR(50) NOT NULL,
    address VARCHAR(100) NOT NULL,
    is_24hr BOOLEAN NOT NULL,
    open_time TIME,
    close_time TIME,
    ownership_type ENUM('franchise', 'corporate') NOT NULL,
    PRIMARY KEY (store_id),
    -- 24시간이 아닌 매장은 영업 시작과 종료 시각이 모두 있어야 한다.
    CHECK (
        is_24hr = TRUE
        OR (
            open_time IS NOT NULL
            AND close_time IS NOT NULL
        )
    ),
    -- 24시간 매장은 영업 시각을 비워 둔다.
    CHECK (
        is_24hr = FALSE
        OR (
            open_time IS NULL
            AND close_time IS NULL
        )
    )
);

CREATE TABLE Customer (
    customer_id INT NOT NULL,
    loyalty_id VARCHAR(20),
    name VARCHAR(50),
    phone CHAR(11),
    email VARCHAR(100),
    PRIMARY KEY (customer_id)
);

CREATE TABLE Sales_Transaction (
    transaction_id INT NOT NULL,
    store_id INT NOT NULL,
    customer_id INT NOT NULL,
    datetime DATETIME NOT NULL,
    payment_method ENUM('cash', 'card', 'mobile') NOT NULL,
    total_amount DECIMAL(10, 2) NOT NULL,
    PRIMARY KEY (transaction_id),
    FOREIGN KEY (store_id) REFERENCES Store (store_id),
    FOREIGN KEY (customer_id) REFERENCES Customer (customer_id),
    CHECK (total_amount >= 0),
    -- 기간 조건 질의(최근 한 달, 이번 분기)에 쓰는 인덱스
    INDEX idx_sales_datetime (datetime)
);

CREATE TABLE Product (
    upc CHAR(13) NOT NULL,
    name VARCHAR(50) NOT NULL,
    brand VARCHAR(50) NOT NULL,
    category VARCHAR(50) NOT NULL,
    package_type VARCHAR(30),
    size VARCHAR(20),
    price DECIMAL(8, 2) NOT NULL,
    PRIMARY KEY (upc),
    CHECK (price >= 0)
);

CREATE TABLE Vendor (
    vendor_id INT NOT NULL,
    name VARCHAR(50) NOT NULL,
    phone CHAR(11),
    email VARCHAR(100),
    PRIMARY KEY (vendor_id)
);

-- 거래 당시 가격(unit_price)을 따로 저장한다. 상품 가격이 바뀌어도 과거 매출은 그대로 남는다.
CREATE TABLE Transaction_Item (
    transaction_id INT NOT NULL,
    upc CHAR(13) NOT NULL,
    quantity INT NOT NULL,
    unit_price DECIMAL(8, 2) NOT NULL,
    PRIMARY KEY (transaction_id, upc),
    FOREIGN KEY (transaction_id) REFERENCES Sales_Transaction (transaction_id),
    FOREIGN KEY (upc) REFERENCES Product (upc),
    CHECK (quantity > 0),
    CHECK (unit_price >= 0)
);

CREATE TABLE Inventory (
    store_id INT NOT NULL,
    upc CHAR(13) NOT NULL,
    inventory_qty INT NOT NULL,
    reorder_threshold INT NOT NULL,
    reorder_qty INT NOT NULL,
    PRIMARY KEY (store_id, upc),
    FOREIGN KEY (store_id) REFERENCES Store (store_id),
    FOREIGN KEY (upc) REFERENCES Product (upc),
    CHECK (inventory_qty >= 0),
    CHECK (reorder_threshold >= 0),
    CHECK (reorder_qty > 0)
);

-- 공급 시각을 기본 키에 넣어 같은 업체가 같은 상품을 여러 번 공급한 이력을 모두 남긴다.
CREATE TABLE Supplies (
    vendor_id INT NOT NULL,
    upc CHAR(13) NOT NULL,
    quantity INT NOT NULL,
    unit_supply_price DECIMAL(8, 2) NOT NULL,
    supply_datetime DATETIME NOT NULL,
    PRIMARY KEY (
        vendor_id,
        upc,
        supply_datetime
    ),
    FOREIGN KEY (vendor_id) REFERENCES Vendor (vendor_id),
    FOREIGN KEY (upc) REFERENCES Product (upc),
    CHECK (quantity > 0),
    CHECK (unit_supply_price >= 0)
);
