#include "parser.hpp"
#include <cctype>

namespace ciao {

bool isValueToken(TokType type) {
    return type == TokType::String || type == TokType::Int || type == TokType::Float;
}

static std::string upper(const std::string& s) {
    std::string r = s;
    for (char& c : r)
        c = (char)std::toupper((unsigned char)c);
    return r;
}

namespace {

struct Parser {
    const std::vector<Token>& toks;
    size_t pos = 0;
    std::string error;
    size_t errorPos = 0;
    bool failed = false;
    int depth = 0;
    static const int kMaxDepth = 200;

    explicit Parser(const std::vector<Token>& t) : toks(t) {}

    void skipTrivia() {
        while (pos < toks.size() &&
               (toks[pos].type == TokType::Whitespace || toks[pos].type == TokType::Comment))
            ++pos;
    }
    const Token* peek() {
        skipTrivia();
        if (pos >= toks.size())
            return nullptr;
        return &toks[pos];
    }
    bool atKeyword(const char* kw) {
        const Token* t = peek();
        return t && t->type == TokType::Keyword && upper(t->text) == kw;
    }
    bool consumeKeyword(const char* kw) {
        if (atKeyword(kw)) {
            ++pos;
            return true;
        }
        return false;
    }
    bool fail(const std::string& msg) {
        if (!failed) {
            failed = true;
            error = msg;
            const Token* t = peek();
            errorPos = t ? t->begin : (toks.empty() ? 0 : toks.back().begin);
        }
        return false;
    }
    std::unique_ptr<Node> makeLeaf(const std::string& kind) {
        const Token& t = toks[pos];
        auto n = std::make_unique<Node>();
        n->kind = kind;
        n->text = t.text;
        n->begin = t.begin;
        n->end = t.end;
        n->tokType = t.type;
        ++pos;
        return n;
    }
    std::unique_ptr<Node> makeNode(const std::string& kind,
                                   std::vector<std::unique_ptr<Node>> kids) {
        auto n = std::make_unique<Node>();
        n->kind = kind;
        n->children = std::move(kids);
        if (!n->children.empty()) {
            n->begin = n->children.front()->begin;
            n->end = n->children.back()->end;
        }
        return n;
    }

    std::unique_ptr<Node> parseStatement() {
        if (atKeyword("SELECT")) {
            auto n = parseSelect();
            if (!n)
                return nullptr;
            if (peek() && peek()->type == TokType::Semicolon) {
                auto semi = makeLeaf("Semicolon");
                std::vector<std::unique_ptr<Node>> kids;
                kids.push_back(std::move(n));
                kids.push_back(std::move(semi));
                n = makeNode("Statement", std::move(kids));
            }
            return n;
        }
        if (atKeyword("INSERT"))
            return parseInsert();
        fail("expected SELECT or INSERT");
        return nullptr;
    }

    std::unique_ptr<Node> parseSelect() {
        std::vector<std::unique_ptr<Node>> kids;
        if (!consumeKeyword("SELECT")) {
            fail("expected SELECT");
            return nullptr;
        }
        kids.push_back(makeLeaf("Keyword")); // SELECT
        // select list: '*' or ident [, ident]*
        const Token* t = peek();
        if (!t) {
            fail("expected column list");
            return nullptr;
        }
        if (t->type == TokType::Op && t->text == "*") {
            kids.push_back(makeLeaf("Star"));
        } else {
            auto first = parseIdent();
            if (!first)
                return nullptr;
            kids.push_back(std::move(first));
            while (peek() && peek()->type == TokType::Comma) {
                kids.push_back(makeLeaf("Comma"));
                auto id = parseIdent();
                if (!id)
                    return nullptr;
                kids.push_back(std::move(id));
            }
        }
        if (!consumeKeyword("FROM")) {
            fail("expected FROM");
            return nullptr;
        }
        kids.push_back(makeLeaf("Keyword")); // FROM
        auto table = parseIdent();
        if (!table)
            return nullptr;
        kids.push_back(std::move(table));
        if (atKeyword("WHERE")) {
            kids.push_back(makeLeaf("Keyword"));
            auto e = parseExpr();
            if (!e)
                return nullptr;
            kids.push_back(std::move(e));
        }
        if (atKeyword("ORDER")) {
            kids.push_back(makeLeaf("Keyword"));
            if (!consumeKeyword("BY")) {
                fail("expected BY");
                return nullptr;
            }
            kids.push_back(makeLeaf("Keyword"));
            auto id = parseIdent();
            if (!id)
                return nullptr;
            kids.push_back(std::move(id));
            while (peek() && peek()->type == TokType::Comma) {
                kids.push_back(makeLeaf("Comma"));
                id = parseIdent();
                if (!id)
                    return nullptr;
                kids.push_back(std::move(id));
            }
            if (atKeyword("ASC") || atKeyword("DESC"))
                kids.push_back(makeLeaf("Keyword"));
        }
        if (atKeyword("LIMIT")) {
            kids.push_back(makeLeaf("Keyword"));
            const Token* lt = peek();
            if (!lt || lt->type != TokType::Int) {
                fail("expected integer after LIMIT");
                return nullptr;
            }
            kids.push_back(makeLeaf("Literal"));
        }
        return makeNode("Select", std::move(kids));
    }

    std::unique_ptr<Node> parseInsert() {
        std::vector<std::unique_ptr<Node>> kids;
        if (!consumeKeyword("INSERT")) {
            fail("expected INSERT");
            return nullptr;
        }
        kids.push_back(makeLeaf("Keyword"));
        if (!consumeKeyword("INTO")) {
            fail("expected INTO");
            return nullptr;
        }
        kids.push_back(makeLeaf("Keyword"));
        auto table = parseIdent();
        if (!table)
            return nullptr;
        kids.push_back(std::move(table));
        if (peek() && peek()->type == TokType::LParen) {
            kids.push_back(makeLeaf("LParen"));
            auto id = parseIdent();
            if (!id)
                return nullptr;
            kids.push_back(std::move(id));
            while (peek() && peek()->type == TokType::Comma) {
                kids.push_back(makeLeaf("Comma"));
                id = parseIdent();
                if (!id)
                    return nullptr;
                kids.push_back(std::move(id));
            }
            if (!peek() || peek()->type != TokType::RParen) {
                fail("expected )");
                return nullptr;
            }
            kids.push_back(makeLeaf("RParen"));
        }
        if (!consumeKeyword("VALUES")) {
            fail("expected VALUES");
            return nullptr;
        }
        kids.push_back(makeLeaf("Keyword"));
        if (!peek() || peek()->type != TokType::LParen) {
            fail("expected (");
            return nullptr;
        }
        kids.push_back(makeLeaf("LParen"));
        auto e = parseExpr();
        if (!e)
            return nullptr;
        kids.push_back(std::move(e));
        while (peek() && peek()->type == TokType::Comma) {
            kids.push_back(makeLeaf("Comma"));
            e = parseExpr();
            if (!e)
                return nullptr;
            kids.push_back(std::move(e));
        }
        if (!peek() || peek()->type != TokType::RParen) {
            fail("expected )");
            return nullptr;
        }
        kids.push_back(makeLeaf("RParen"));
        return makeNode("Insert", std::move(kids));
    }

    std::unique_ptr<Node> parseIdent() {
        const Token* t = peek();
        if (!t || t->type != TokType::Ident) {
            fail("expected identifier");
            return nullptr;
        }
        return makeLeaf("Ident");
    }

    std::unique_ptr<Node> parseExpr() {
        if (++depth > kMaxDepth) {
            fail("expression nesting too deep");
            --depth;
            return nullptr;
        }
        auto n = parseOr();
        --depth;
        return n;
    }

    std::unique_ptr<Node> parseOr() {
        auto lhs = parseAnd();
        if (!lhs)
            return nullptr;
        while (atKeyword("OR")) {
            auto op = makeLeaf("Keyword");
            auto rhs = parseAnd();
            if (!rhs)
                return nullptr;
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(std::move(lhs));
            kids.push_back(std::move(op));
            kids.push_back(std::move(rhs));
            lhs = makeNode("Expr", std::move(kids));
        }
        return lhs;
    }
    std::unique_ptr<Node> parseAnd() {
        auto lhs = parseCompare();
        if (!lhs)
            return nullptr;
        while (atKeyword("AND")) {
            auto op = makeLeaf("Keyword");
            auto rhs = parseCompare();
            if (!rhs)
                return nullptr;
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(std::move(lhs));
            kids.push_back(std::move(op));
            kids.push_back(std::move(rhs));
            lhs = makeNode("Expr", std::move(kids));
        }
        return lhs;
    }
    std::unique_ptr<Node> parseCompare() {
        auto lhs = parseAdd();
        if (!lhs)
            return nullptr;
        const Token* t = peek();
        if (t && t->type == TokType::Op &&
            (t->text == "=" || t->text == "<" || t->text == ">" || t->text == "<=" ||
             t->text == ">=" || t->text == "!=" || t->text == "<>")) {
            auto op = makeLeaf("Op");
            auto rhs = parseAdd();
            if (!rhs)
                return nullptr;
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(std::move(lhs));
            kids.push_back(std::move(op));
            kids.push_back(std::move(rhs));
            lhs = makeNode("Expr", std::move(kids));
        }
        return lhs;
    }
    std::unique_ptr<Node> parseAdd() {
        auto lhs = parseMul();
        if (!lhs)
            return nullptr;
        while (peek() && peek()->type == TokType::Op &&
               (peek()->text == "+" || peek()->text == "-")) {
            auto op = makeLeaf("Op");
            auto rhs = parseMul();
            if (!rhs)
                return nullptr;
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(std::move(lhs));
            kids.push_back(std::move(op));
            kids.push_back(std::move(rhs));
            lhs = makeNode("Expr", std::move(kids));
        }
        return lhs;
    }
    std::unique_ptr<Node> parseMul() {
        auto lhs = parseUnary();
        if (!lhs)
            return nullptr;
        while (peek() && peek()->type == TokType::Op &&
               (peek()->text == "*" || peek()->text == "/" || peek()->text == "%")) {
            auto op = makeLeaf("Op");
            auto rhs = parseUnary();
            if (!rhs)
                return nullptr;
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(std::move(lhs));
            kids.push_back(std::move(op));
            kids.push_back(std::move(rhs));
            lhs = makeNode("Expr", std::move(kids));
        }
        return lhs;
    }
    std::unique_ptr<Node> parseUnary() {
        if (atKeyword("NOT")) {
            auto kw = makeLeaf("Keyword");
            auto e = parseUnary();
            if (!e)
                return nullptr;
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(std::move(kw));
            kids.push_back(std::move(e));
            return makeNode("Expr", std::move(kids));
        }
        if (peek() && peek()->type == TokType::Op && (peek()->text == "-" || peek()->text == "+")) {
            auto op = makeLeaf("Op");
            auto e = parseUnary();
            if (!e)
                return nullptr;
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(std::move(op));
            kids.push_back(std::move(e));
            return makeNode("Expr", std::move(kids));
        }
        return parsePrimary();
    }
    std::unique_ptr<Node> parsePrimary() {
        const Token* t = peek();
        if (!t) {
            fail("expected expression");
            return nullptr;
        }
        if (t->type == TokType::LParen) {
            auto lp = makeLeaf("LParen");
            auto e = parseExpr();
            if (!e)
                return nullptr;
            if (!peek() || peek()->type != TokType::RParen) {
                fail("expected )");
                return nullptr;
            }
            auto rp = makeLeaf("RParen");
            std::vector<std::unique_ptr<Node>> kids;
            kids.push_back(std::move(lp));
            kids.push_back(std::move(e));
            kids.push_back(std::move(rp));
            return makeNode("Expr", std::move(kids));
        }
        if (t->type == TokType::String || t->type == TokType::Int || t->type == TokType::Float) {
            auto n = makeLeaf("Literal");
            n->value = true;
            return n;
        }
        if (t->type == TokType::Keyword) {
            std::string u = upper(t->text);
            if (u == "TRUE" || u == "FALSE" || u == "NULL") {
                auto n = makeLeaf("Literal");
                n->value = true;
                return n;
            }
            fail("unexpected keyword in expression: " + t->text);
            return nullptr;
        }
        if (t->type == TokType::Ident) {
            auto id = makeLeaf("Ident");
            const Token* nt = peek();
            if (nt && nt->type == TokType::LParen) {
                auto lp = makeLeaf("LParen");
                std::vector<std::unique_ptr<Node>> kids;
                kids.push_back(std::move(id));
                kids.push_back(std::move(lp));
                if (!peek() || peek()->type != TokType::RParen) {
                    auto arg = parseExpr();
                    if (!arg)
                        return nullptr;
                    kids.push_back(std::move(arg));
                    while (peek() && peek()->type == TokType::Comma) {
                        kids.push_back(makeLeaf("Comma"));
                        arg = parseExpr();
                        if (!arg)
                            return nullptr;
                        kids.push_back(std::move(arg));
                    }
                }
                if (!peek() || peek()->type != TokType::RParen) {
                    fail("expected )");
                    return nullptr;
                }
                kids.push_back(makeLeaf("RParen"));
                return makeNode("FuncCall", std::move(kids));
            }
            return id;
        }
        fail("unexpected token in expression: " + t->text);
        return nullptr;
    }
};

} // namespace

ParseResult parse(const std::vector<Token>& tokens) {
    ParseResult r;
    Parser p(tokens);
    auto stmt = p.parseStatement();
    if (!stmt) {
        r.ok = false;
        r.error = p.error.empty() ? "parse error" : p.error;
        r.errorPos = p.errorPos;
        return r;
    }
    const Token* extra = p.peek();
    if (extra && extra->type != TokType::Eof) {
        r.ok = false;
        r.error = "unexpected trailing token: " + extra->text;
        r.errorPos = extra->begin;
        return r;
    }
    r.ok = true;
    r.root = std::move(stmt);
    return r;
}

} // namespace ciao
