#include "example_app.hpp"

namespace ciao {

namespace {

TaintedString T(const std::string& s) {
    return TaintedString::trusted(s);
}
TaintedString U(const std::string& s) {
    return TaintedString::untrusted(s);
}

bool make(const std::string& name, Example& e) {
    e.name = name;
    e.expectedIsCiao = false;
    e.hasExpected = false;
    e.paperPattern = false;

    // ---- Ray & Ligatti 2012, Section 1 and Section 2 (motivating examples) ----
    if (name == "rl12_sec1_password_or_1eq1") {
        // Application: "SELECT balance FROM acct WHERE password='" + input + "'"
        e.kind = "A";
        e.output = T("SELECT balance FROM acct WHERE password='") + U("' OR 1=1 --") + T("'");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec1_pin_exit") {
        e.kind = "A";
        e.output = T("SELECT balance FROM acct WHERE pin=") + U("exit()");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec1_two_strings_f_e") {
        // Section 2.1: application takes two strings f and e and outputs
        // SELECT * FROM properties WHERE filename='<f>.<e>'
        e.kind = "B";
        e.output =
            T("SELECT * FROM properties WHERE filename='") + U("f") + T(".") + U("e") + T("'");
        e.expectedIsCiao = false;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec2_flag_true") {
        e.kind = "B";
        e.output = T("SELECT * FROM t WHERE flag=") + U("TRUE");
        e.expectedIsCiao = false;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec2_flag_aaaa") {
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE flag=") + U("aaaa");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec4_2_password_true") {
        e.kind = "B";
        e.output = T("SELECT balance FROM acct WHERE password = ") + U("TRUE");
        e.expectedIsCiao = false;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec4_2_safefunction") {
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE f=") + U("safeFunction") + T("()");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec4_2_math_pi_exit") {
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE f=") + U("Math.pi") + T("+") + T("exit()");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec5_1_str_fname") {
        // Theorem 9, STR_LITERAL: 'fname' becomes 'f' + GLOBAL + 'name'
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE f='") + U("f' + GLOBAL + 'name") + T("'");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec5_1_int_100") {
        // Theorem 9, INT_LITERAL: -100 becomes -1 * exit() * 2 - 100
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE x=") + U("-1 * exit() * 2 - 100");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec5_1_float_11E34") {
        // Theorem 9, FLOAT_LITERAL: 11E-34 becomes 11E1 * exit() *2 - 34
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE x=") + U("11E1 * exit() *2 - 34");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec5_1_false") {
        // Theorem 9, TRUE/FALSE: FALSE becomes FALSE OR 1000 > GLOBAL OR FALSE
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE flag=") + U("FALSE OR 1000 > GLOBAL OR FALSE");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_sec5_1_null") {
        // Theorem 9, NULL: NULL + 3 becomes NULL + exit() + NULL + 3
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE x=") + U("NULL + exit() + NULL + 3");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }

    // ---- Ray & Ligatti 2012, Section 3.3, Figure 2, the 11 worked examples ----
    // Injected symbols are the underlined text in the paper.
    if (name == "rl12_fig2_1") {
        e.kind = "A";
        e.output = T("SELECT balance FROM acct WHERE password='") + U("' OR 1=1 --") + T("'");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_2") {
        e.kind = "A";
        e.output = T("SELECT balance FROM acct WHERE pin=") + U("exit()");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_3") {
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE flag=1000") + U(">GLOBAL");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_4") {
        e.kind = "B";
        e.output =
            T("SELECT * FROM properties WHERE filename='") + U("f") + T(".") + U("e") + T("'");
        e.expectedIsCiao = false;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_5") {
        e.kind = "A";
        e.output = T("SELECT balance FROM acct WHERE pin=exit") + U("()");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_6") {
        e.kind = "A";
        e.output = T("SELECT balance FROM acct WHERE pin=aaaa") + U("()");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_7") {
        e.kind = "B";
        e.output = T("SELECT * FROM t WHERE flag=") + U("TRUE");
        e.expectedIsCiao = false;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_8") {
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE flag=") + U("aaaa()");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_9") {
        e.kind = "A";
        e.output = T("SELECT * FROM t WHERE password=") + U("password");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_10") {
        // CREATE TABLE t (name CHAR(40)) with 40 injected. The toy parser does not have
        // CREATE TABLE; implementation A still flags 40 as a tainted non-value token
        // (all tokens in CREATE TABLE are code), and implementation B flags because the
        // program does not parse and 40 is not inside any closed value.
        e.kind = "A";
        e.output = T("CREATE TABLE t (name CHAR(") + U("40") + T("))");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }
    if (name == "rl12_fig2_11") {
        e.kind = "B";
        e.output = T("SELECT * FROM t WHERE name=") + U("'x'");
        e.expectedIsCiao = false;
        e.hasExpected = true;
        e.paperPattern = true;
        return true;
    }

    // ---- Cetin, Goldgof & Ligatti 2019 examples ----
    if (name == "cgl19_fig2b_valid_column") {
        // Figure 2b: user input is a valid column name in ORDER BY (dynamic identifier).
        e.kind = "C";
        e.output = T("SELECT * FROM Contact ORDER BY ") + U("firstName");
        e.expectedIsCiao = true; // tainted identifier is code under RL12
        e.hasExpected = true;
        e.paperPattern = false;
        return true;
    }
    if (name == "cgl19_fig2c_case_subquery") {
        // Figure 2c: malicious CASE/subquery input through ORDER BY.
        e.kind = "D";
        e.output = T("SELECT * FROM Contact ORDER BY ") +
                   U("(CASE WHEN (SELECT COUNT(*) FROM Demographic WHERE firstName='John' AND "
                     "lastName='Doe') > 0 THEN Contact.lastName ELSE Contact.firstName END)");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = false;
        return true;
    }
    if (name == "cgl19_fig3b_union_column") {
        // Figure 3b: column-name injection via UNION.
        e.kind = "D";
        e.output = T("SELECT * FROM Customer WHERE ") +
                   U("age BETWEEN 18 AND 65 UNION SELECT * FROM Admin --") +
                   T(" BETWEEN 18 AND 65");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = false;
        return true;
    }
    if (name == "cgl19_fig4b_table_piggyback") {
        // Figure 4b: table-name injection with piggy-backed statements.
        e.kind = "D";
        e.output = T("INSERT INTO ") +
                   U("Customer (name, isAdmin) VALUES ('Mallory', 'True'); DELETE FROM Admin; --") +
                   T(" (isAdmin) VALUES ('False')");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = false;
        return true;
    }

    // ---- Dennis et al. 2024 examples / patterns ----
    if (name == "d24_fig2_sleep_identifier_list") {
        // Figure 2, item 1: ORDER BY injection ", SLEEP(1000)".
        e.kind = "D";
        e.output = T("SELECT * FROM records ORDER BY ,") + U("SLEEP(1000)") + T(" id");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = false;
        return true;
    }
    if (name == "d24_fig2_select_keyword") {
        // Figure 2, item 2: ORDER BY injection ", SELECT".
        e.kind = "D";
        e.output = T("SELECT * FROM records ORDER BY ,") + U(", SELECT") + T(" id");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = false;
        return true;
    }
    if (name == "d24_fig5_sleep_alias") {
        // Figure 5b: table-name injection "(SELECT SLEEP(10000)) as t --".
        e.kind = "D";
        e.output = T("SELECT * FROM ") + U("(SELECT SLEEP(10000)) as t --") + T(" WHERE 1=1");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = false;
        return true;
    }
    if (name == "d24_cve2020_8520_order_by") {
        // CVE-2020-8520: ORDER BY concatenation of POST parameter.
        e.kind = "D";
        e.output = T("SELECT * FROM live_records ORDER BY ") + U("id; DROP TABLE live_records --");
        e.expectedIsCiao = true;
        e.hasExpected = true;
        e.paperPattern = false;
        return true;
    }

    return false;
}

} // namespace

bool buildExample(const std::string& name, Example& out) {
    return make(name, out);
}

std::vector<std::string> exampleNames() {
    return {
        "rl12_sec1_password_or_1eq1",
        "rl12_sec1_pin_exit",
        "rl12_sec1_two_strings_f_e",
        "rl12_sec2_flag_true",
        "rl12_sec2_flag_aaaa",
        "rl12_sec4_2_password_true",
        "rl12_sec4_2_safefunction",
        "rl12_sec4_2_math_pi_exit",
        "rl12_sec5_1_str_fname",
        "rl12_sec5_1_int_100",
        "rl12_sec5_1_float_11E34",
        "rl12_sec5_1_false",
        "rl12_sec5_1_null",
        "rl12_fig2_1",
        "rl12_fig2_2",
        "rl12_fig2_3",
        "rl12_fig2_4",
        "rl12_fig2_5",
        "rl12_fig2_6",
        "rl12_fig2_7",
        "rl12_fig2_8",
        "rl12_fig2_9",
        "rl12_fig2_10",
        "rl12_fig2_11",
        "cgl19_fig2b_valid_column",
        "cgl19_fig2c_case_subquery",
        "cgl19_fig3b_union_column",
        "cgl19_fig4b_table_piggyback",
        "d24_fig2_sleep_identifier_list",
        "d24_fig2_select_keyword",
        "d24_fig5_sleep_alias",
        "d24_cve2020_8520_order_by",
    };
}

} // namespace ciao
