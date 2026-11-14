// Symbol table for the semantic checker: a tree of scopes, each a name map.
// The table owns every Scope and Symbol; scopes are never freed on pop, so
// Symbol pointers stay valid for later passes.

#pragma once

#include "types.hpp"
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace vyoma {
namespace semantic {

enum class SymbolKind {
    Variable,
    Parameter,
    AxisVar,
    Function,
    Builtin
};

struct Symbol {
    std::string name;
    SymbolKind kind;
    const Type* type = nullptr;
    int line = 0;
    int col = 0;
    // Flags filled in by the checker and read by the AST optimizer.
    bool is_readonly = false;
    bool is_mutated = false;
    bool is_pure = true;
    bool is_global = false;
    bool is_reduction = false;
    std::uint32_t axis_deps = 0;  // O1g: sweep axes this local depends on
    std::vector<std::string> parameter_names;
    std::vector<const Type*> parameter_types;
};

class Scope {
public:
    Scope* parent = nullptr;
    std::unordered_map<std::string, Symbol*> table;
    // Set for a sweep body; assets are read-only there.
    bool is_sweep_body = false;

    explicit Scope(Scope* p = nullptr, bool is_sweep = false)
        : parent(p), is_sweep_body(is_sweep) {}

    bool insert(Symbol* sym) {
        if (!sym) return false;
        if (table.find(sym->name) != table.end()) {
            return false; // Redeclaration in same scope
        }
        table[sym->name] = sym;
        return true;
    }

    Symbol* lookup_local(const std::string& name) const {
        auto it = table.find(name);
        if (it != table.end()) {
            return it->second;
        }
        return nullptr;
    }

    // Search this scope, then each enclosing scope.
    Symbol* lookup(const std::string& name) const {
        for (const Scope* s = this; s != nullptr; s = s->parent) {
            auto it = s->table.find(name);
            if (it != s->table.end()) {
                return it->second;
            }
        }
        return nullptr;
    }
};

class SymbolTable {
private:
    std::vector<std::unique_ptr<Scope>> scopes_;
    std::vector<std::unique_ptr<Symbol>> symbols_;
    Scope* current_scope_ = nullptr;
    Scope* global_scope_ = nullptr;

public:
    SymbolTable() {
        global_scope_ = push_scope();
    }

    Scope* push_scope(bool is_sweep = false) {
        auto s = std::make_unique<Scope>(current_scope_, is_sweep);
        Scope* ptr = s.get();
        scopes_.push_back(std::move(s));
        current_scope_ = ptr;
        return ptr;
    }

    // Return to the parent scope; the global scope is never popped.
    void pop_scope() {
        if (current_scope_ && current_scope_->parent) {
            current_scope_ = current_scope_->parent;
        }
    }

    Scope* current_scope() const { return current_scope_; }
    Scope* global_scope() const { return global_scope_; }

    // Create a symbol in the current scope. Returns nullptr on redeclaration.
    Symbol* declare(const std::string& name, SymbolKind kind, const Type* type,
                    int line, int col, bool is_readonly = false) {
        auto sym = std::make_unique<Symbol>();
        sym->name = name;
        sym->kind = kind;
        sym->type = type;
        sym->line = line;
        sym->col = col;
        sym->is_readonly = is_readonly;
        sym->is_global = current_scope_ == global_scope_;

        Symbol* ptr = sym.get();
        symbols_.push_back(std::move(sym));

        if (!current_scope_->insert(ptr)) {
            return nullptr; // Indicates redeclaration error
        }
        return ptr;
    }

    Symbol* lookup(const std::string& name) const {
        if (!current_scope_) return nullptr;
        return current_scope_->lookup(name);
    }

    Symbol* lookup_local(const std::string& name) const {
        if (!current_scope_) return nullptr;
        return current_scope_->lookup_local(name);
    }
};

} // namespace semantic
} // namespace vyoma
