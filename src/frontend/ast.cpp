#include "langc/frontend/ast.h"

#include <memory>
#include <utility>
#include <vector>

namespace langc::frontend {
namespace {

void pushExpr(std::unique_ptr<Expr>& expr, std::vector<std::unique_ptr<Expr>>& pending) {
    if (expr != nullptr) {
        pending.push_back(std::move(expr));
    }
}

void pushBlock(std::unique_ptr<Block>& block, std::vector<std::unique_ptr<Block>>& pending) {
    if (block != nullptr) {
        pending.push_back(std::move(block));
    }
}

void detachChildren(Expr& expr, std::vector<std::unique_ptr<Expr>>& pending,
                    std::vector<std::unique_ptr<Block>>& blocks) {
    switch (expr.kind) {
    case Expr::Kind::Unary:
        pushExpr(expr.operand, pending);
        break;
    case Expr::Kind::Binary:
        pushExpr(expr.lhs, pending);
        pushExpr(expr.rhs, pending);
        break;
    case Expr::Kind::Call:
        for (std::unique_ptr<Expr>& argument : expr.arguments) {
            pushExpr(argument, pending);
        }
        expr.arguments.clear();
        break;
    case Expr::Kind::If:
        pushExpr(expr.condition, pending);
        pushBlock(expr.then_block, blocks);
        pushBlock(expr.else_block, blocks);
        pushExpr(expr.else_if, pending);
        break;
    case Expr::Kind::While:
        pushExpr(expr.condition, pending);
        pushBlock(expr.while_body, blocks);
        break;
    case Expr::Kind::For:
        pushExpr(expr.condition, pending);
        pushBlock(expr.for_body, blocks);
        if (expr.for_init != nullptr) {
            pushExpr(expr.for_init->expr, pending);
            expr.for_init.reset();
        }
        if (expr.for_step != nullptr) {
            pushExpr(expr.for_step->expr, pending);
            expr.for_step.reset();
        }
        break;
    case Expr::Kind::Block:
        pushBlock(expr.block, blocks);
        break;
    case Expr::Kind::Unsafe:
        pushBlock(expr.block, blocks);
        break;
    case Expr::Kind::Cast:
        pushExpr(expr.operand, pending);
        break;
    case Expr::Kind::StructLiteral:
        for (FieldInit& init : expr.field_inits) {
            pushExpr(init.value, pending);
        }
        expr.field_inits.clear();
        break;
    case Expr::Kind::Field:
        pushExpr(expr.base, pending);
        break;
    case Expr::Kind::ArrayLiteral:
        for (std::unique_ptr<Expr>& element : expr.elements) {
            pushExpr(element, pending);
        }
        expr.elements.clear();
        pushExpr(expr.repeat_value, pending);
        break;
    case Expr::Kind::Index:
        pushExpr(expr.base, pending);
        pushExpr(expr.index, pending);
        break;
    case Expr::Kind::Match:
        pushExpr(expr.scrutinee, pending);
        for (MatchArm& arm : expr.match_arms) {
            pushExpr(arm.value, pending);
        }
        expr.match_arms.clear();
        break;
    case Expr::Kind::Integer:
    case Expr::Kind::Float:
    case Expr::Kind::Bool:
    case Expr::Kind::Name:
    case Expr::Kind::Unit:
    case Expr::Kind::Error:
        break;
    }
}

void detachChildren(Block& block, std::vector<std::unique_ptr<Expr>>& pending) {
    for (Stmt& statement : block.statements) {
        pushExpr(statement.expr, pending);
        pushExpr(statement.place, pending);
    }
    block.statements.clear();
    pushExpr(block.tail, pending);
}

} // namespace

// Iterative teardown keeps long left-deep expression chains from overflowing the
// C++ call stack (for example, 100k unary or additive operators).
Expr::~Expr() {
    std::vector<std::unique_ptr<Expr>> pending;
    std::vector<std::unique_ptr<Block>> blocks;
    detachChildren(*this, pending, blocks);
    while (!pending.empty() || !blocks.empty()) {
        while (!pending.empty()) {
            std::unique_ptr<Expr> node = std::move(pending.back());
            pending.pop_back();
            detachChildren(*node, pending, blocks);
        }
        while (!blocks.empty()) {
            std::unique_ptr<Block> node_block = std::move(blocks.back());
            blocks.pop_back();
            detachChildren(*node_block, pending);
        }
    }
}

} // namespace langc::frontend
