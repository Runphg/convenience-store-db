-- 데이터 검증 쿼리
-- 1번과 2번은 결과가 비어 있어야 정상이다.

-- 1. 거래 총액이 품목별 (수량 x 거래 당시 가격)의 합과 다른 거래
SELECT
    st.transaction_id,
    st.total_amount,
    SUM(ti.quantity * ti.unit_price) AS item_sum
FROM Sales_Transaction st
JOIN Transaction_Item ti ON st.transaction_id = ti.transaction_id
GROUP BY st.transaction_id, st.total_amount
HAVING st.total_amount <> SUM(ti.quantity * ti.unit_price);

-- 2. 품목이 하나도 없는 거래
SELECT st.transaction_id
FROM Sales_Transaction st
LEFT JOIN Transaction_Item ti ON st.transaction_id = ti.transaction_id
WHERE ti.transaction_id IS NULL;

-- 3. 거래 당시 가격과 현재 상품 가격이 다른 품목 (참고용)
--    unit_price를 따로 저장했기 때문에 가격이 바뀌어도 과거 매출이 그대로 남는다.
SELECT
    ti.transaction_id,
    p.name AS product_name,
    ti.unit_price AS price_at_sale,
    p.price AS current_price
FROM Transaction_Item ti
JOIN Product p ON ti.upc = p.upc
WHERE ti.unit_price <> p.price;
