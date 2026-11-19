/*************************************************
 * File: test_mysql.cc
 * Description: Comprehensive Unit & Integration tests for mysql.h and mysql.cc
 * Tests: Basic CRUD, Prepared Statements, Variadic Binder, Transactions,
 *        Connection Pool (MySQLManager), and MySQLUtil.
 *************************************************/

#include "db/mysql.h"
#include "logger.h"
#include "macro.h"
#include <iostream>
#include <map>
#include <cassert>

static rare::Logger::ptr g_logger = RARE_LOG_ROOT();

static std::map<std::string, std::string> get_db_params() {
    std::map<std::string, std::string> params;
    params["host"] = "127.0.0.1";
    params["port"] = "3306";
    params["user"] = "gs";
    params["passwd"] = "1";
    params["dbname"] = "csylar";
    return params;
}

// -----------------------------------------------------------------------------
// [Test 1] Basic CRUD Operations & MySQLRes
// -----------------------------------------------------------------------------
void test_basic_crud(rare::MySQL::ptr db) {
    RARE_LOG_INFO(g_logger) << "========== [1] Testing Basic CRUD & MySQLRes ==========";

    // 1. Create table
    int rt = db->execute(
        "CREATE TABLE IF NOT EXISTS test_users ("
        "id INT AUTO_INCREMENT PRIMARY KEY, "
        "name VARCHAR(64) NOT NULL, "
        "age INT NOT NULL, "
        "salary DOUBLE NOT NULL"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;");
    RARE_ASSERT(rt == 0);

    // 2. Clear previous test data
    rt = db->execute("TRUNCATE TABLE test_users;");
    RARE_ASSERT(rt == 0);

    // 3. Formatted Insert
    rt = db->execute("INSERT INTO test_users (name, age, salary) VALUES ('%s', %d, %f);", "Alice", 25, 6500.5);
    RARE_ASSERT(rt == 0);
    int64_t id1 = db->getLastInsertId();
    RARE_ASSERT(id1 > 0);

    rt = db->execute("INSERT INTO test_users (name, age, salary) VALUES ('%s', %d, %f);", "Bob", 30, 8000.0);
    RARE_ASSERT(rt == 0);
    rt = db->execute("INSERT INTO test_users (name, age, salary) VALUES ('%s', %d, %f);", "Charlie", 28, 7500.0);
    RARE_ASSERT(rt == 0);
    rt = db->execute("INSERT INTO test_users (name, age, salary) VALUES ('%s', %d, %f);", "David", 35, 12000.0);
    RARE_ASSERT(rt == 0);
    rt = db->execute("INSERT INTO test_users (name, age, salary) VALUES ('%s', %d, %f);", "Eve", 22, 5000.0);
    RARE_ASSERT(rt == 0);

    // 4. Query and verify MySQLRes
    auto res = db->query("SELECT id, name, age, salary FROM test_users ORDER BY id ASC;");
    RARE_ASSERT(res != nullptr);
    RARE_ASSERT(res->getDataCount() == 5);
    RARE_ASSERT(res->getColumnCount() == 4);

    int count = 0;
    while (res->next()) {
        int id = res->getInt32(0);
        std::string name = res->getString(1);
        int age = res->getInt32(2);
        double salary = res->getDouble(3);
        RARE_LOG_DEBUG(g_logger) << "id=" << id << " name=" << name
                                 << " age=" << age << " salary=" << salary;
        count++;
    }
    RARE_ASSERT(count == 5);

    // 5. Test foreach callback
    auto res2 = db->query("SELECT id, name FROM test_users ORDER BY id ASC;");
    RARE_ASSERT(res2 != nullptr);
    auto mysql_res = std::dynamic_pointer_cast<rare::MySQLRes>(res2);
    RARE_ASSERT(mysql_res != nullptr);
    int foreach_count = 0;
    mysql_res->foreach([&foreach_count](MYSQL_ROW row, int field_count, int row_no) -> bool {
        RARE_ASSERT(field_count == 2);
        foreach_count++;
        return true;
    });
    RARE_ASSERT(foreach_count == 5);

    // 6. Update & verify affected rows
    rt = db->execute("UPDATE test_users SET salary = %f WHERE name = '%s';", 9999.0, "Alice");
    RARE_ASSERT(rt == 0);
    RARE_ASSERT(db->getAffectedRows() == 1);

    auto res3 = db->query("SELECT salary FROM test_users WHERE name = 'Alice';");
    RARE_ASSERT(res3 && res3->next());
    RARE_ASSERT(res3->getDouble(0) == 9999.0);

    // 7. Delete
    rt = db->execute("DELETE FROM test_users WHERE name = '%s';", "Eve");
    RARE_ASSERT(rt == 0);
    RARE_ASSERT(db->getAffectedRows() == 1);

    auto res4 = db->query("SELECT COUNT(*) FROM test_users;");
    RARE_ASSERT(res4 && res4->next());
    RARE_ASSERT(res4->getInt32(0) == 4);

    RARE_LOG_INFO(g_logger) << "Basic CRUD & MySQLRes test PASSED!";
}

// -----------------------------------------------------------------------------
// [Test 2] Prepared Statements (MySQLStmt & MySQLStmtRes)
// -----------------------------------------------------------------------------
void test_prepared_statements(rare::MySQL::ptr db) {
    RARE_LOG_INFO(g_logger) << "========== [2] Testing MySQLStmt Prepared Statements ==========";

    // 1. Prepared INSERT
    auto ins_stmt = rare::MySQLStmt::Create(db, "INSERT INTO test_users (name, age, salary) VALUES (?, ?, ?);");
    RARE_ASSERT(ins_stmt != nullptr);
    ins_stmt->bindString(1, "Frank");
    ins_stmt->bindInt32(2, 40);
    ins_stmt->bindDouble(3, 15000.0);
    int rt = ins_stmt->execute();
    RARE_ASSERT(rt == 0);
    RARE_ASSERT(ins_stmt->getLastInsertId() > 0);

    // 2. Prepared SELECT with parameter binding
    auto sel_stmt = rare::MySQLStmt::Create(db, "SELECT id, name, age, salary FROM test_users WHERE age >= ? AND salary >= ? ORDER BY id ASC;");
    RARE_ASSERT(sel_stmt != nullptr);
    sel_stmt->bindInt32(1, 30);
    sel_stmt->bindDouble(2, 8000.0);

    auto stmt_res = sel_stmt->query();
    RARE_ASSERT(stmt_res != nullptr);
    RARE_ASSERT(stmt_res->getColumnCount() == 4);

    int rows = 0;
    while (stmt_res->next()) {
        int id = stmt_res->getInt32(0);
        std::string name = stmt_res->getString(1);
        int age = stmt_res->getInt32(2);
        double salary = stmt_res->getDouble(3);
        RARE_LOG_DEBUG(g_logger) << "Prepared stmt result: id=" << id << " name=" << name
                                 << " age=" << age << " salary=" << salary;
        RARE_ASSERT(age >= 30);
        RARE_ASSERT(salary >= 8000.0);
        rows++;
    }
    RARE_ASSERT(rows >= 2); // Bob (30, 8000), David (35, 12000), Frank (40, 15000)

    RARE_LOG_INFO(g_logger) << "MySQLStmt Prepared Statements test PASSED!";
}

// -----------------------------------------------------------------------------
// [Test 3] Variadic Binder (execStmt & queryStmt)
// -----------------------------------------------------------------------------
void test_variadic_binder(rare::MySQL::ptr db) {
    RARE_LOG_INFO(g_logger) << "========== [3] Testing Variadic Binder (execStmt & queryStmt) ==========";

    // 1. Variadic execStmt with string literal, int, double
    int rt = db->execStmt("INSERT INTO test_users (name, age, salary) VALUES (?, ?, ?);", "Grace", 27, 8800.0);
    RARE_ASSERT(rt == 0);

    // 2. Variadic execStmt with std::string
    std::string henry = "Henry";
    int32_t henry_age = 33;
    double henry_salary = 9500.5;
    rt = db->execStmt("INSERT INTO test_users (name, age, salary) VALUES (?, ?, ?);", henry, henry_age, henry_salary);
    RARE_ASSERT(rt == 0);

    // 3. Variadic queryStmt
    auto res = db->queryStmt("SELECT id, name, age, salary FROM test_users WHERE name = ?;", "Grace");
    RARE_ASSERT(res != nullptr);
    RARE_ASSERT(res->next());
    RARE_ASSERT(res->getString(1) == "Grace");
    RARE_ASSERT(res->getInt32(2) == 27);
    RARE_ASSERT(res->getDouble(3) == 8800.0);

    // 4. Variadic queryStmt with multiple criteria
    auto res2 = db->queryStmt("SELECT name, salary FROM test_users WHERE name = ? AND age = ?;", "Henry", 33);
    RARE_ASSERT(res2 != nullptr);
    RARE_ASSERT(res2->next());
    RARE_ASSERT(res2->getString(0) == "Henry");
    RARE_ASSERT(res2->getDouble(1) == 9500.5);

    RARE_LOG_INFO(g_logger) << "Variadic Binder test PASSED!";
}

// -----------------------------------------------------------------------------
// [Test 4] Transactions (Commit & Rollback)
// -----------------------------------------------------------------------------
void test_transactions(rare::MySQL::ptr db) {
    RARE_LOG_INFO(g_logger) << "========== [4] Testing MySQLTransaction (Commit & Rollback) ==========";

    // 1. Create accounts table
    int rt = db->execute(
        "CREATE TABLE IF NOT EXISTS test_accounts ("
        "id INT AUTO_INCREMENT PRIMARY KEY, "
        "account VARCHAR(64) NOT NULL, "
        "balance DOUBLE NOT NULL"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;");
    RARE_ASSERT(rt == 0);
    rt = db->execute("TRUNCATE TABLE test_accounts;");
    RARE_ASSERT(rt == 0);

    // 2. Test Transaction Rollback
    auto trans = db->openTransaction(false);
    RARE_ASSERT(trans != nullptr);
    rt = trans->execute("INSERT INTO test_accounts (account, balance) VALUES ('Acc_Rollback', 1000.0);");
    RARE_ASSERT(rt == 0);
    bool rb_ok = trans->rollback();
    RARE_ASSERT(rb_ok);

    // Verify record was rolled back
    auto res = db->query("SELECT COUNT(*) FROM test_accounts WHERE account = 'Acc_Rollback';");
    RARE_ASSERT(res && res->next());
    RARE_ASSERT(res->getInt32(0) == 0);

    // 3. Test Transaction Commit
    trans = db->openTransaction(false);
    RARE_ASSERT(trans != nullptr);
    rt = trans->execute("INSERT INTO test_accounts (account, balance) VALUES ('Acc_Commit1', 2000.0);");
    RARE_ASSERT(rt == 0);
    rt = trans->execute("INSERT INTO test_accounts (account, balance) VALUES ('Acc_Commit2', 3000.0);");
    RARE_ASSERT(rt == 0);
    bool commit_ok = trans->commit();
    RARE_ASSERT(commit_ok);

    // Verify committed records exist
    auto res2 = db->query("SELECT COUNT(*) FROM test_accounts WHERE account LIKE 'Acc_Commit%';");
    RARE_ASSERT(res2 && res2->next());
    RARE_ASSERT(res2->getInt32(0) == 2);

    RARE_LOG_INFO(g_logger) << "MySQLTransaction test PASSED!";
}

// -----------------------------------------------------------------------------
// [Test 5] Connection Pool & MySQLManager
// -----------------------------------------------------------------------------
void test_connection_pool() {
    RARE_LOG_INFO(g_logger) << "========== [5] Testing Connection Pool (MySQLManager) ==========";

    auto params = get_db_params();
    rare::MySQLMgr::GetInstance()->registerMySQL("test_pool", params);

    // 1. Acquire connection from pool
    auto conn1 = rare::MySQLMgr::GetInstance()->get("test_pool");
    RARE_ASSERT(conn1 != nullptr);
    RARE_ASSERT(conn1->ping());

    // 2. Acquire a second connection
    auto conn2 = rare::MySQLMgr::GetInstance()->get("test_pool");
    RARE_ASSERT(conn2 != nullptr);
    RARE_ASSERT(conn2->ping());

    // 3. Use manager direct execute / query helpers
    int rt = rare::MySQLMgr::GetInstance()->execute("test_pool",
        "INSERT INTO test_accounts (account, balance) VALUES ('Pool_Acc1', 5000.0);");
    RARE_ASSERT(rt == 0);

    auto res = rare::MySQLMgr::GetInstance()->query("test_pool",
        "SELECT account, balance FROM test_accounts WHERE account = 'Pool_Acc1';");
    RARE_ASSERT(res != nullptr);
    RARE_ASSERT(res->next());
    RARE_ASSERT(res->getString(0) == "Pool_Acc1");
    RARE_ASSERT(res->getDouble(1) == 5000.0);

    // 4. Test manager openTransaction
    auto trans = rare::MySQLMgr::GetInstance()->openTransaction("test_pool", false);
    RARE_ASSERT(trans != nullptr);
    rt = trans->execute("INSERT INTO test_accounts (account, balance) VALUES ('Pool_Trans', 6000.0);");
    RARE_ASSERT(rt == 0);
    RARE_ASSERT(trans->commit());

    auto res2 = rare::MySQLMgr::GetInstance()->query("test_pool",
        "SELECT balance FROM test_accounts WHERE account = 'Pool_Trans';");
    RARE_ASSERT(res2 && res2->next());
    RARE_ASSERT(res2->getDouble(0) == 6000.0);

    RARE_LOG_INFO(g_logger) << "Connection Pool (MySQLManager) test PASSED!";
}

// -----------------------------------------------------------------------------
// [Test 6] High-Level Utility Class (MySQLUtil)
// -----------------------------------------------------------------------------
void test_mysql_util() {
    RARE_LOG_INFO(g_logger) << "========== [6] Testing High-Level Utilities (MySQLUtil) ==========";

    // 1. MySQLUtil::Execute
    int rt = rare::MySQLUtil::Execute("test_pool",
        "UPDATE test_accounts SET balance = balance + 500.0 WHERE account = '%s';", "Pool_Trans");
    RARE_ASSERT(rt == 0);

    // 2. MySQLUtil::Query
    auto res = rare::MySQLUtil::Query("test_pool",
        "SELECT balance FROM test_accounts WHERE account = 'Pool_Trans';");
    RARE_ASSERT(res != nullptr);
    RARE_ASSERT(res->next());
    RARE_ASSERT(res->getDouble(0) == 6500.0);

    // 3. MySQLUtil::TryExecute & TryQuery
    rt = rare::MySQLUtil::TryExecute("test_pool", 3,
        "UPDATE test_accounts SET balance = balance + 100.0 WHERE account = 'Pool_Trans';");
    RARE_ASSERT(rt == 0);

    auto res2 = rare::MySQLUtil::TryQuery("test_pool", 3,
        "SELECT balance FROM test_accounts WHERE account = 'Pool_Trans';");
    RARE_ASSERT(res2 && res2->next());
    RARE_ASSERT(res2->getDouble(0) == 6600.0);

    RARE_LOG_INFO(g_logger) << "MySQLUtil test PASSED!";
}

// -----------------------------------------------------------------------------
// Main Entrance
// -----------------------------------------------------------------------------
int main() {
    RARE_LOG_INFO(g_logger) << "==================================================";
    RARE_LOG_INFO(g_logger) << "STARTING MYSQL UNIT & INTEGRATION TESTS";
    RARE_LOG_INFO(g_logger) << "==================================================";

    auto params = get_db_params();
    auto db = std::make_shared<rare::MySQL>(params);
    if (!db->connect()) {
        RARE_LOG_ERROR(g_logger) << "Failed to connect to MySQL database! Check service status & credentials.";
        return 1;
    }
    RARE_LOG_INFO(g_logger) << "Successfully connected to MySQL database: " << params["dbname"];

    // Run test cases
    test_basic_crud(db);
    test_prepared_statements(db);
    test_variadic_binder(db);
    test_transactions(db);
    test_connection_pool();
    test_mysql_util();

    RARE_LOG_INFO(g_logger) << "==================================================";
    RARE_LOG_INFO(g_logger) << "ALL MYSQL TESTS COMPLETED AND PASSED SUCCESSFULLY!";
    RARE_LOG_INFO(g_logger) << "==================================================";
    return 0;
}
