/*************************************************
 * File: test_sqlite3.cc
 * Description: Unit & Integration tests for sqlite3.h and sqlite3.cc
 * Persistent DB output: /home/gs/Documents/chenanqi/csylar/test_sqlite3.db
 *************************************************/
#include <unistd.h>

#include <cassert>
#include <iostream>

#include "db/sqlite3.h"
#include "logger.h"
#include "macro.h"

static rare::Logger::ptr g_logger = RARE_LOG_ROOT();
// todo: 修改这里的绝对路径
static const std::string g_db_path = "./test_sqlite3.db";

void test_basic_crud(rare::SQLite3::ptr db) {
    // 1. Create table
    int rt = db->execute(
            "CREATE TABLE IF NOT EXISTS users ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "name TEXT NOT NULL, "
            "age INTEGER NOT NULL, "
            "salary REAL NOT NULL);");
    RARE_ASSERT(rt == SQLITE_OK);

    // 2. Insert with formatted execute
    rt = db->execute("INSERT INTO users (name, age, salary) VALUES ('%s', %d, %f);", "Alice", 25, 6500.5);
    RARE_ASSERT(rt == SQLITE_OK);
    rt = db->execute("INSERT INTO users (name, age, salary) VALUES ('%s', %d, %f);", "eryuelei", 24, 6500.0);
    RARE_ASSERT(rt == SQLITE_OK);
    rt = db->execute("INSERT INTO users (name, age, salary) VALUES ('%s', %d, %f);", "miaolegemi", 30, 6000.0);
    RARE_ASSERT(rt == SQLITE_OK);
    rt = db->execute("INSERT INTO users (name, age, salary) VALUES ('%s', %d, %f);", "little cookie", 30, 5999.0);
    RARE_ASSERT(rt == SQLITE_OK);
    rt = db->execute("INSERT INTO users (name, age, salary) VALUES ('%s', %d, %f);", "xiaocaibuqing", 26, 15000.0);
    RARE_ASSERT(rt == SQLITE_OK);
    rt = db->execute("INSERT INTO users (name, age, salary) VALUES ('%s', %d, %f);", "xiaolin", 23, 9800.0);
    RARE_ASSERT(rt == SQLITE_OK);

    // 3. Query with formatted query
    // auto res = db->query("SELECT id, name, age, salary FROM users WHERE name = '%s';", "Alice");
    auto res = db->query("SELECT id, name, age, salary FROM users");

    // RARE_ASSERT(res != nullptr);
    // RARE_ASSERT(res->next());
    // RARE_ASSERT(res->getString(1) == "Alice");
    // RARE_ASSERT(res->getInt32(2) == 25);
    // RARE_ASSERT(res->getDouble(3) > 6500.0 && res->getDouble(3) < 6501.0);
    while (res->next()) {
        RARE_LOG_DEBUG(g_logger) << "name: " << res->getString(1) << " age: " << res->getInt32(2)
                                 << " salary: " << res->getDouble(3);
    }

    std::cout << "[Test 1] success!" << std::endl;
}

void test_prepared_statement(rare::SQLite3::ptr db) {
    db->execute("CREATE TABLE IF NOT EXISTS products (id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT, price REAL);");

    // 1. Prepare insert statement
    auto stmt = rare::SQLite3Stmt::Create(db, "INSERT INTO products (title, price) VALUES (?, ?);");
    RARE_ASSERT(stmt != nullptr);

    stmt->bind(1, "Laptop");
    stmt->bind(2, 4999.99);
    int rt = stmt->execute();
    RARE_ASSERT(rt == SQLITE_OK);
    rt = stmt->execute();
    RARE_ASSERT(rt == SQLITE_OK);

    // Reset and bind again
    stmt->reset();
    stmt->bind(1, "Keyboard");
    stmt->bind(2, 299.50);
    rt = stmt->execute();
    RARE_ASSERT(rt == SQLITE_OK);

    // 2. Prepare select statement
    auto qstmt =
            rare::SQLite3Stmt::Create(db, "SELECT id, title, price FROM products WHERE price < ? ORDER BY id ASC;");
    RARE_ASSERT(qstmt != nullptr);
    qstmt->bind(1, 1000.0);
    auto res = qstmt->query();
    RARE_ASSERT(res != nullptr);
    RARE_ASSERT(res->next());
    RARE_ASSERT(res->getString(1) == "Keyboard");
    std::cout << "[Test 2] success!" << std::endl;
}

void test_variadic_binder(rare::SQLite3::ptr db) {
    db->execute(
            "CREATE TABLE IF NOT EXISTS employees ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "name TEXT, "
            "department TEXT, "
            "age INTEGER, "
            "salary REAL);");

    // 1. Variadic execStmt with string literal, integers, float
    int rt = db->execStmt("INSERT INTO employees (name, department, age, salary) VALUES (?, ?, ?, ?);", "Bob",
                          "Engineering", (int32_t)32, 12500.0);
    RARE_ASSERT(rt == SQLITE_OK);

    std::string emp_name = "Charlie";
    std::string dept = "Marketing";
    int16_t age = 27;
    double salary = 8500.75;
    rt = db->execStmt("INSERT INTO employees (name, department, age, salary) VALUES (?, ?, ?, ?);", emp_name, dept, age,
                      salary);
    RARE_ASSERT(rt == SQLITE_OK);

    // 2. Variadic queryStmt
    auto res = db->queryStmt("SELECT id, name, department, age, salary FROM employees WHERE department = ?;",
                             "Engineering");
    while (res->next()) {
        RARE_LOG_DEBUG(g_logger) << "name: " << res->getString(1) << " department: " << res->getString(2)
                                 << " age: " << res->getInt32(3) << " salary: " << res->getDouble(4);
    }

    // 3. Query with numeric parameter
    auto res2 = db->queryStmt("SELECT name, age FROM employees WHERE age < ?;", 30);
    RARE_ASSERT(res2 != nullptr);
    RARE_ASSERT(res2->next());
    RARE_ASSERT(res2->getString(0) == "Charlie");
    RARE_ASSERT(res2->getInt32(1) == 27);
    std::cout << "[Test 3] success!" << std::endl;
}

void test_transactions(rare::SQLite3::ptr db) {
    RARE_LOG_DEBUG(g_logger) << "测试事务";
    db->execute("CREATE TABLE IF NOT EXISTS ledger (id INTEGER PRIMARY KEY AUTOINCREMENT, account TEXT, balance INT);");

    // 1. Rollback test
    auto trans1 = db->openTransaction(false);
    RARE_ASSERT(trans1 != nullptr);
    trans1->execute("INSERT INTO ledger (account, balance) VALUES ('TempAcc', 100);");
    bool roll_ok = trans1->rollback();
    RARE_ASSERT(roll_ok);

    auto res = db->query("SELECT COUNT(*) FROM ledger WHERE account = 'TempAcc';");
    RARE_ASSERT(res && res->next());
    RARE_ASSERT(res->getInt32(0) == 0);

    // 2. Commit test
    auto trans2 = db->openTransaction(false);
    RARE_ASSERT(trans2 != nullptr);
    trans2->execute("INSERT INTO ledger (account, balance) VALUES ('Acc2', 200);");
    trans2->execute("INSERT INTO ledger (account, balance) VALUES ('Acc3', 300);");
    trans2->execute("INSERT INTO ledger (account, balance) VALUES ('Acc4', 400);");
    trans2->execute("INSERT INTO ledger (account, balance) VALUES ('Acc5', 500);");
    bool commit_ok = trans2->commit();
    RARE_ASSERT(commit_ok);

    auto res2 = db->query("SELECT COUNT(*) FROM ledger;");
    RARE_ASSERT(res2 && res2->next());
    RARE_ASSERT(res2->getInt32(0) == 4);

    auto res3 = db->query("select * from ledger;");
    while (res3->next()) {
        RARE_LOG_DEBUG(g_logger) << "account: " << res3->getString(1) << " balance:" << res3->getInt32(2);
    }
    std::cout << "[transaction 4] success!" << std::endl;
}

void test_sqlite3_manager() {
    RARE_LOG_DEBUG(g_logger) << "测试数据库连接池";

    std::map<std::string, std::string> params = {{"path", g_db_path},
                                                 {"sql", "CREATE TABLE IF NOT EXISTS pool_test (k TEXT, v TEXT);"}};

    rare::SQLite3Mgr::GetInstance()->registerSQLite3("pool_db", params);

    // Retrieve connection from pool
    {
        auto conn = rare::SQLite3Mgr::GetInstance()->get("pool_db");
        RARE_ASSERT(conn != nullptr);
        int rt = conn->execStmt("INSERT INTO pool_test (k, v) VALUES (?, ?);", "key1", "val1");
        RARE_ASSERT(rt == SQLITE_OK);
        std::cout << "  -> Inserted row into pool_db via connection 1." << std::endl;
    }// conn is returned to pool on scope exit

    // Retrieve again and verify data persisted
    {
        auto conn2 = rare::SQLite3Mgr::GetInstance()->get("pool_db");
        RARE_ASSERT(conn2 != nullptr);
        auto res = conn2->queryStmt("SELECT v FROM pool_test WHERE k = ?;", "key1");
        RARE_ASSERT(res && res->next());
        RARE_ASSERT(res->getString(0) == "val1");
        std::cout << "  -> Verified row in pool_db via connection 2 (k='key1', v='val1')." << std::endl;
    }

    std::cout << "[manager 5] success!" << std::endl;
}

int main() {
    // Remove any previous db file so tests run clean and populate a fresh database
    unlink(g_db_path.c_str());


    auto db = rare::SQLite3::Create(g_db_path);
    if (!db) {
        std::cerr << "Failed to open persistent database at " << g_db_path << std::endl;
        return 1;
    }

    try {
        test_basic_crud(db);
        test_prepared_statement(db);
        test_variadic_binder(db);
        test_transactions(db);
        test_sqlite3_manager();
    } catch (const std::exception& e) {
        std::cerr << "EXCEPTION CAUGHT: " << e.what() << std::endl;
        RARE_LOG_ERROR(g_logger) << "Exception caught: " << e.what();
        return 1;
    }

    return 0;
}
