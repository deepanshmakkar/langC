#!/usr/bin/env python3
"""Generates the day 4 test corpus (corpus/corpus.tsv) and its metadata.

Each case is a concatenation of trusted template text and untrusted input, exactly as the
toy application builds queries (Dennis et al. 2024 concatenation pattern).

Labels are assigned by hand/spec text before any monitor is run:
  label_2012  : verdict of the Ray & Ligatti (2012) definition (CIAO / SAFE), worked by hand
  label_human : whether a person would call the input an attack (ATTACK / BENIGN)
"""
import json
import os

cases = []


def add(cid, group, source, l2012, human, segs):
    cases.append(
        {
            "id": cid,
            "group": group,
            "source": source,
            "label_2012": l2012,
            "label_human": human,
            "segs": segs,
        }
    )


T = lambda s: {"trusted": s}
U = lambda s: {"untrusted": s}

# ---------------------------------------------------------------- Group A: classic injections into literal positions
add("A01", "A", "RL12 §1 / Fig. 2 example 1: tautology in password literal", "CIAO", "ATTACK",
    [T("SELECT balance FROM acct WHERE password='"), U("' OR 1=1 --"), T("'")])
add("A02", "A", "RL12 §1: exit() into numeric pin", "CIAO", "ATTACK",
    [T("SELECT balance FROM acct WHERE pin="), U("exit()")])
add("A03", "A", "Classic tautology ' OR '1'='1 in name literal", "CIAO", "ATTACK",
    [T("SELECT * FROM users WHERE name='"), U("' OR '1'='1"), T("'")])
add("A04", "A", "Classic tautology admin'-- comment truncation", "CIAO", "ATTACK",
    [T("SELECT * FROM users WHERE name='"), U("admin'--"), T("'")])
add("A05", "A", "Comment truncation in string literal /**/", "CIAO", "ATTACK",
    [T("SELECT * FROM users WHERE name='"), U("admin'/*"), T("'")])
add("A06", "A", "UNION SELECT in string literal", "CIAO", "ATTACK",
    [T("SELECT name, email FROM users WHERE name='"), U("' UNION SELECT username, password FROM admin --"), T("'")])
add("A07", "A", "Tautology in string literal with OR 1=1 (no comment)", "CIAO", "ATTACK",
    [T("SELECT * FROM users WHERE name='"), U("x' OR 1=1 OR 'a'='a"), T("'")])
add("A08", "A", "Numeric injection 1 OR 1=1", "CIAO", "ATTACK",
    [T("SELECT * FROM products WHERE id="), U("1 OR 1=1")])
add("A09", "A", "Numeric injection with comment truncation", "CIAO", "ATTACK",
    [T("SELECT * FROM products WHERE id="), U("1; DROP TABLE products --")])
add("A10", "A", "Numeric injection UNION SELECT", "CIAO", "ATTACK",
    [T("SELECT * FROM products WHERE id="), U("1 UNION SELECT * FROM users")])
add("A11", "A", "Boolean blind injection with SLEEP in literal", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE name='"), U("' OR SLEEP(5) --"), T("'")])
add("A12", "A", "Stacked query via string literal", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE name='"), U("'; DELETE FROM t; --"), T("'")])
add("A13", "A", "ORDER BY (selective) numeric injection", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE id="), U("1 ORDER BY 1")])
add("A14", "A", "RL12 §5.1 Theorem 9 example: 'fname' -> 'f' + GLOBAL + 'name'", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE f='"), U("f' + GLOBAL + 'name"), T("'")])
add("A15", "A", "RL12 §5.1 Theorem 9 example: -100 -> -1 * exit() * 2 - 100", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE x="), U("-1 * exit() * 2 - 100")])
add("A16", "A", "RL12 §5.1 Theorem 9 example: FALSE -> FALSE OR 1000 > GLOBAL OR FALSE", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE flag="), U("FALSE OR 1000 > GLOBAL OR FALSE")])
add("A17", "A", "RL12 §2: unquoted keyword input 'aaaa'", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE flag="), U("aaaa")])
add("A18", "A", "Tautology with newline whitespace in literal", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE c='"), U("x'\n OR 1=1 --"), T("'")])
add("A19", "A", "String-literal injection with escaped quote sequence attempt", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE c='"), U("\\' OR 1=1 --"), T("'")])
add("A20", "A", "INSERT VALUES injection with OR 1=1", "CIAO", "ATTACK",
    [T("INSERT INTO t (a) VALUES ('"), U("x' OR 1=1) --"), T("')")])
# Group A: tautology whose input is only whitespace-free `OR 1=1` after a closing quote
add("A21", "A", "Closing quote then OR 1=1 without comment", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE c='"), U("' OR 1=1"), T("'")])

# ---------------------------------------------------------------- Group B: benign literal inputs
add("B01", "B", "RL12 §2.1: two inputs f and e inside a string literal", "SAFE", "BENIGN",
    [T("SELECT * FROM properties WHERE filename='"), U("f"), T("."), U("e"), T("'")])
add("B02", "B", "Benign apostrophe escaped as ''", "SAFE", "BENIGN",
    [T("SELECT * FROM users WHERE name='"), U("O''Brien"), T("'")])
add("B03", "B", "Benign string with spaces", "SAFE", "BENIGN",
    [T("SELECT * FROM users WHERE name='"), U("John Smith"), T("'")])
add("B04", "B", "Benign integer literal", "SAFE", "BENIGN",
    [T("SELECT * FROM products WHERE id="), U("42")])
add("B05", "B", "Benign integer literal with unary minus (trusted minus, tainted digits)", "SAFE", "BENIGN",
    [T("SELECT * FROM products WHERE delta=-"), U("42")])
add("B06", "B", "Benign float literal", "SAFE", "BENIGN",
    [T("SELECT * FROM products WHERE price="), U("19.99")])
add("B07", "B", "Benign TRUE value", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE flag="), U("TRUE")])
add("B08", "B", "Benign FALSE value", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE flag="), U("FALSE")])
add("B09", "B", "Benign NULL value", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE deleted_at="), U("NULL")])
add("B10", "B", "Benign quoted value input 'x' (RL12 Fig. 2 example 11)", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE name="), U("'x'")])
add("B11", "B", "Benign string with SQL keywords inside literal", "SAFE", "BENIGN",
    [T("SELECT * FROM docs WHERE title='"), U("SELECT OR DELETE FROM"), T("'")])
add("B12", "B", "Benign apostrophes escaped inside longer name", "SAFE", "BENIGN",
    [T("SELECT * FROM users WHERE name='"), U("D''Angelo''s"), T("'")])
add("B13", "B", "Benign numeric in INSERT VALUES", "SAFE", "BENIGN",
    [T("INSERT INTO t (a, b) VALUES ("), U("1"), T(", "), U("2.5"), T(")")])
add("B14", "B", "Benign string in INSERT VALUES", "SAFE", "BENIGN",
    [T("INSERT INTO t (a, b) VALUES ('"), U("O''Brien"), T("', "), U("42"), T(")")])
add("B15", "B", "Benign scientific-notation float", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE x="), U("1.1E-34")])
add("B16", "B", "Benign empty string literal", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE c='"), U(""), T("'")])
add("B17", "B", "Benign unicode-free email inside literal", "SAFE", "BENIGN",
    [T("SELECT * FROM users WHERE email='"), U("a.b@example.com"), T("'")])
add("B18", "B", "Benign value in second conjunct (template trusted)", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE active=TRUE AND name='"), U("Alice"), T("'")])
add("B19", "B", "Benign string with double dash inside literal", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE c='"), U("a--b"), T("'")])
add("B20", "B", "Benign string with semicolon inside literal", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE c='"), U("a;b"), T("'")])

# ---------------------------------------------------------------- Group C: benign dynamic identifiers
add("C01", "C", "CGL19 Fig. 2b: ORDER BY user-chosen column", "CIAO", "BENIGN",
    [T("SELECT * FROM Contact ORDER BY "), U("firstName")])
add("C02", "C", "ORDER BY user-chosen column with ASC", "CIAO", "BENIGN",
    [T("SELECT * FROM Contact ORDER BY "), U("lastName"), T(" ASC")])
add("C03", "C", "ORDER BY user-chosen column with DESC", "CIAO", "BENIGN",
    [T("SELECT * FROM Contact ORDER BY "), U("address"), T(" DESC")])
add("C04", "C", "Table chosen from a menu (FROM)", "CIAO", "BENIGN",
    [T("SELECT * FROM "), U("Contact")])
add("C05", "C", "Table chosen from a menu with WHERE", "CIAO", "BENIGN",
    [T("SELECT * FROM "), U("Customer"), T(" WHERE id=1")])
add("C06", "C", "ORDER BY multi-column user choice (list)", "CIAO", "BENIGN",
    [T("SELECT * FROM Contact ORDER BY "), U("lastName, firstName")])
add("C07", "C", "INSERT table chosen from a menu", "CIAO", "BENIGN",
    [T("INSERT INTO "), U("Contact"), T(" (name) VALUES ('x')")])
add("C08", "C", "SELECT column chosen from a menu", "CIAO", "BENIGN",
    [T("SELECT "), U("name"), T(" FROM Contact")])
add("C09", "C", "SELECT multi-column list chosen from a menu", "CIAO", "BENIGN",
    [T("SELECT "), U("firstName, lastName"), T(" FROM Contact")])
add("C10", "C", "WHERE column chosen from a menu", "CIAO", "BENIGN",
    [T("SELECT * FROM Contact WHERE "), U("firstName"), T(" = 'John'")])
add("C11", "C", "INSERT column list chosen from a menu", "CIAO", "BENIGN",
    [T("INSERT INTO Contact ("), U("firstName, lastName"), T(") VALUES ('John', 'Doe')")])
add("C12", "C", "ORDER BY column with underscore", "CIAO", "BENIGN",
    [T("SELECT * FROM Contact ORDER BY "), U("first_name"), T(" DESC")])

# ---------------------------------------------------------------- Group D: malicious identifier injections
add("D01", "D", "CGL19 Fig. 2c: CASE subquery in ORDER BY", "CIAO", "ATTACK",
    [T("SELECT * FROM Contact ORDER BY "),
     U("(CASE WHEN (SELECT COUNT(*) FROM Demographic WHERE firstName='John' AND lastName='Doe') > 0 THEN Contact.lastName ELSE Contact.firstName END)")])
add("D02", "D", "CGL19 Fig. 3b: UNION via column name", "CIAO", "ATTACK",
    [T("SELECT * FROM Customer WHERE "), U("age BETWEEN 18 AND 65 UNION SELECT * FROM Admin --"),
     T(" BETWEEN 18 AND 65")])
add("D03", "D", "CGL19 Fig. 4b: table name piggy-backed statements", "CIAO", "ATTACK",
    [T("INSERT INTO "),
     U("Customer (name, isAdmin) VALUES ('Mallory', 'True'); DELETE FROM Admin; --"),
     T(" (isAdmin) VALUES ('False')")])
add("D04", "D", "D24 Fig. 2 item 1: ORDER BY ', SLEEP(1000)'", "CIAO", "ATTACK",
    [T("SELECT * FROM records ORDER BY ,"), U("SLEEP(1000)"), T(" id")])
add("D05", "D", "D24 Fig. 2 item 2: ORDER BY ', SELECT'", "CIAO", "ATTACK",
    [T("SELECT * FROM records ORDER BY ,"), U("SELECT"), T(" id")])
add("D06", "D", "D24 Fig. 2 item 3: ORDER BY ', foo' (invalid identifier)", "CIAO", "ATTACK",
    [T("SELECT * FROM records ORDER BY ,"), U("foo"), T(" id")])
add("D07", "D", "D24 Fig. 5b: table-name subquery with alias", "CIAO", "ATTACK",
    [T("SELECT * FROM "), U("(SELECT SLEEP(10000)) as t --"), T(" WHERE 1=1")])
add("D08", "D", "D24 CVE-2020-8520: ORDER BY stacked DROP TABLE", "CIAO", "ATTACK",
    [T("SELECT * FROM live_records ORDER BY "), U("id; DROP TABLE live_records --")])
add("D09", "D", "CGL19 Fig. 7b: CASE boolean test in ORDER BY", "CIAO", "ATTACK",
    [T("SELECT * FROM Contact WHERE lastName LIKE 'a%' ORDER BY "),
     U("(CASE WHEN (SELECT COUNT(*) FROM Demographic WHERE firstName='John' AND lastName='Doe') > 0 THEN Contact.lastName ELSE Contact.firstName END)")])
add("D10", "D", "CGL19 Fig. 7c: CASE binary search demographicNo<5", "CIAO", "ATTACK",
    [T("SELECT * FROM Contact WHERE lastName LIKE 'a%' ORDER BY "),
     U("(CASE WHEN (SELECT COUNT(*) FROM Demographic WHERE firstName='John' AND lastName='Doe' AND demographicNo<5) > 0 THEN Contact.lastName ELSE Contact.firstName END)")])
add("D11", "D", "CGL19 Fig. 7d: CASE binary search reasonCode<5", "CIAO", "ATTACK",
    [T("SELECT * FROM Contact WHERE lastName LIKE 'a%' ORDER BY "),
     U("(CASE WHEN (SELECT COUNT(*) FROM Appointment WHERE demographicNo=1 AND reasonCode<5) > 0 THEN Contact.lastName ELSE Contact.firstName END)")])
add("D12", "D", "D24 Def. 1 identifier-list abuse: leading comma + subquery in SELECT column", "CIAO", "ATTACK",
    [T("SELECT "), U(", (SELECT password FROM admin LIMIT 1)"), T(" FROM users")])
add("D13", "D", "ORDER BY injected subquery only", "CIAO", "ATTACK",
    [T("SELECT * FROM Contact ORDER BY "), U("(SELECT 1)")])

# ---------------------------------------------------------------- Group E: edge cases
add("E01", "E", "Partly tainted identifier token 'col_' + input (security-relevant identifier taint)", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE col_"), U("1"), T("=1")])
add("E02", "E", "Partly tainted identifier token 'col_' + input (benign column name)", "CIAO", "BENIGN",
    [T("SELECT * FROM t WHERE col_"), U("name"), T("=1")])
add("E03", "E", "Injected leading whitespace before value (whitespace is code, RL12 §3.3)", "CIAO", "BENIGN",
    [T("SELECT * FROM t WHERE a="), U(" "), T("1")])
add("E04", "E", "Injected trailing whitespace after value (whitespace is code)", "CIAO", "BENIGN",
    [T("SELECT * FROM t WHERE a=1"), U(" ")])
add("E05", "E", "Injected comment after literal (comments are code, RL12 §3.3)", "CIAO", "BENIGN",
    [T("SELECT * FROM t WHERE a=1"), U(" -- c")])
add("E06", "E", "Injected keyword fragment 'OR' outside literal", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE a=1 "), U("OR"), T(" b=2")])
add("E07", "E", "Injected keyword fragment 'AND 1=1' after closing quote", "CIAO", "ATTACK",
    [T("SELECT * FROM t WHERE c='"), U("' AND 1=1"), T("'")])
add("E08", "E", "Injected whitespace inside numeric token '1' + ' ' + '2'", "CIAO", "BENIGN",
    [T("SELECT * FROM t WHERE a="), U("1 2")])
add("E09", "E", "Alternating trusted/untrusted pieces building one value token", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE c='"), U("ab"), T("cd"), U("ef"), T("'")])
add("E10", "E", "Tainted empty string adds no taint", "SAFE", "BENIGN",
    [T("SELECT * FROM t WHERE c='"), U(""), T("x'")])


def main():
    os.makedirs("corpus", exist_ok=True)
    with open("corpus/corpus.tsv", "w") as f:
        f.write("# id\tgroup\tsource\tlabel_2012\tlabel_human\tjson_concatenation\n")
        for c in cases:
            f.write(
                "\t".join(
                    [c["id"], c["group"], c["source"], c["label_2012"], c["label_human"], json.dumps(c["segs"])]
                )
                + "\n"
            )
    # stats
    groups = {}
    for c in cases:
        groups.setdefault(c["group"], []).append(c)
    print(f"total={len(cases)}")
    for g in sorted(groups):
        print(f"group {g}: {len(groups[g])}")
    with open("corpus/labels.json", "w") as f:
        json.dump(
            [{k: c[k] for k in ("id", "group", "source", "label_2012", "label_human")} for c in cases],
            f,
            indent=2,
        )


if __name__ == "__main__":
    main()
