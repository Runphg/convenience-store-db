# MySQL 클라이언트 라이브러리 위치는 mysql_config로 찾는다.
# 경로가 다르면: make MYSQL_CONFIG=/usr/local/mysql/bin/mysql_config
MYSQL_CONFIG ?= mysql_config

CXX ?= c++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra
CXXFLAGS += $(shell $(MYSQL_CONFIG) --cflags)
LDLIBS += $(shell $(MYSQL_CONFIG) --libs)
LDFLAGS += -Wl,-rpath,$(shell $(MYSQL_CONFIG) --variable=pkglibdir)

store_cli: src/main.cpp
	$(CXX) $(CXXFLAGS) $< -o $@ $(LDFLAGS) $(LDLIBS)

clean:
	rm -f store_cli

.PHONY: clean
