#include "syntax/scopes.h"

#include "base/fault.h"

#include <algorithm>

namespace jsteps {

namespace {

// Objects of the standard that this program does not provide. Using one is
// refused right away; an unknown name of any other kind is an error of the
// running program, as the standard says.
bool isMissingGlobal(std::u16string_view name) {
    static const std::unordered_set<std::u16string_view> names = {
        u"AggregateError", u"ArrayBuffer", u"Atomics", u"await", u"BigInt", u"BigInt64Array", u"BigUint64Array",
        u"DataView", u"decodeURI", u"decodeURIComponent", u"encodeURI", u"encodeURIComponent", u"escape", u"eval",
        u"EvalError", u"FinalizationRegistry", u"Float32Array", u"Float64Array", u"Function", u"globalThis",
        u"Int16Array", u"Int32Array", u"Int8Array", u"Intl", u"Iterator", u"Map", u"Promise", u"Proxy", u"Reflect",
        u"RegExp", u"Set", u"SharedArrayBuffer", u"Symbol", u"Uint16Array", u"Uint32Array", u"Uint8Array",
        u"Uint8ClampedArray", u"unescape", u"URIError", u"WeakMap", u"WeakRef", u"WeakSet"};
    return names.count(name) != 0;
}

}  // namespace

const Scope* ScopeBook::open(ScopeForm form, const Function* function) {
    Scope* scope = tree_.arena.make<Scope>();
    scope->function = function;
    scope->parent = current_ == nullptr ? nullptr : current_->scope;
    Entry* body = current_ == nullptr ? nullptr : current_->body;
    scopes_.push_back({form, static_cast<std::uint32_t>(scopes_.size()), current_, body, scope, {}, {}});
    current_ = &scopes_.back();
    if (form == ScopeForm::Body) {
        current_->body = current_;
    }
    return scope;
}

void ScopeBook::close() { current_ = current_->parent; }

const Scope* ScopeBook::splitBody(const Function* function) {
    current_->form = ScopeForm::Parameters;
    return open(ScopeForm::Body, function);
}

std::vector<CopiedParameter> ScopeBook::repeatedParameters() const {
    std::vector<CopiedParameter> pairs;
    for (const Variable* variable : current_->variables) {
        const Variable* parameter = find(*current_->parent, variable->name);
        if (variable->kind == VariableKind::Var && parameter != nullptr) {
            pairs.push_back({variable, parameter});
        }
    }
    return pairs;
}

Variable* ScopeBook::find(const Entry& scope, const Text* name) const {
    if (scope.variables.empty()) {
        return nullptr;
    }
    const auto found = variables_.find(keyOf(scope, name));
    return found == variables_.end() ? nullptr : found->second;
}

Variable* ScopeBook::create(Entry& scope, const Text* name, VariableKind kind, Position at) {
    Variable* variable = tree_.arena.make<Variable>();
    variable->name = name;
    variable->kind = kind;
    variable->declared = at;
    variable->scope = scope.scope;
    variable->number = count_++;
    scope.variables.push_back(variable);
    variables_.emplace(keyOf(scope, name), variable);
    return variable;
}

Variable* ScopeBook::declare(const Text* name, VariableKind kind, Position at) {
    if (name->units == u"eval" || (name->units == u"arguments" && kind != VariableKind::Arguments)) {
        throw SyntaxFault("'" + name->utf8() + "' cannot be declared or assigned", at);
    }
    if (kind == VariableKind::Var) {
        return declareVar(name, at);
    }
    return declareInScope(name, kind, at);
}

Variable* ScopeBook::declareVar(const Text* name, Position at) {
    const auto collision = [&] {
        return SyntaxFault("'" + name->utf8() + "' has already been declared", at);
    };
    Entry* scope = current_;
    for (; scope->form != ScopeForm::Body; scope = scope->parent) {
        const bool mayRepeat = scope->form == ScopeForm::CaughtName;
        const Variable* other = find(*scope, name);
        if (other != nullptr && !(mayRepeat && other->kind == VariableKind::Caught)) {
            throw collision();
        }
        if (!passedBy_.insert(keyOf(*scope, name)).second) {
            // An earlier declaration has gone the rest of the way already.
            scope = scope->body;
            break;
        }
    }
    if (Variable* known = find(*scope, name)) {
        if (known->kind == VariableKind::Let || known->kind == VariableKind::Const) {
            throw collision();
        }
        return known;
    }
    return create(*scope, name, VariableKind::Var, at);
}

Variable* ScopeBook::declareInScope(const Text* name, VariableKind kind, Position at) {
    Entry& scope = *current_;
    Variable* known = find(scope, name);
    if (kind == VariableKind::Function && scope.form == ScopeForm::Body) {
        // Between the statements of a function body it behaves like var.
        if (known != nullptr && known->kind != VariableKind::Let && known->kind != VariableKind::Const) {
            return known;
        }
    } else if (known == nullptr && passedBy_.count(keyOf(scope, name)) != 0) {
        throw SyntaxFault("'" + name->utf8() + "' has already been declared", at);
    } else if (known == nullptr && scope.parent != nullptr &&
               ((scope.form == ScopeForm::Body && scope.parent->form == ScopeForm::Parameters) ||
                scope.form == ScopeForm::CaughtBlock)) {
        // The names in front of the braces are in a scope of their own, but count as well.
        known = find(*scope.parent, name);
    }
    if (known != nullptr) {
        throw SyntaxFault("'" + name->utf8() + "' has already been declared", at);
    }
    return create(scope, name, kind, at);
}

// The closest scope around a place that has a variable of this name, or null.
ScopeBook::Entry* ScopeBook::findOutwards(Entry* from, const Text* name, const std::vector<Function*>& functions) {
    // From this distance on the result is kept: a deep place may use the same name
    // many times.
    constexpr unsigned kFar = 16;
    const bool isArguments = name->units == u"arguments";
    unsigned distance = 0;
    Entry* scope = from;
    for (; scope != nullptr && find(*scope, name) == nullptr; scope = scope->parent) {
        const Function* owner = scope->scope->function;
        if (isArguments && !owner->isArrow() && owner->form != FunctionForm::Program &&
            scope->scope == owner->parameterScope) {
            functions[owner->index]->arguments = create(*scope, name, VariableKind::Arguments, owner->start);
            break;
        }
        if (++distance == kFar) {
            if (const auto known = found_.find(keyOf(*from, name)); known != found_.end()) {
                return known->second;
            }
        }
    }
    if (distance >= kFar) {
        found_.emplace(keyOf(*from, name), scope);
    }
    return scope;
}

void ScopeBook::bind(const Use& use, const std::vector<Function*>& functions) {
    const Text* name = use.node->name;
    if (Entry* scope = findOutwards(use.scope, name, functions)) {
        Variable* variable = find(*scope, name);
        const Function* owner = scope->scope->function;
        use.node->variable = variable;
        variable->used = variable->used || !use.declares;
        if (use.scope->scope->function != owner) {
            variable->shared = true;
        }
        // Nobody knows when an inner function is called.
        use.node->mayBeUnset = variable->startsUnset() && !use.declares &&
                               (use.offset < variable->readyFrom || scope->form == ScopeForm::Switch ||
                                use.scope->scope->function != owner);
        variable->guarded = variable->guarded || use.node->mayBeUnset;
        return;
    }
    if (name->units == u"Date" && dates_.count(use.node) == 0) {
        throw SyntaxFault("'Date' is only supported in the form Date.now()", use.node->start);
    }
    if (isMissingGlobal(name->units)) {
        throw SyntaxFault("'" + name->utf8() + "' is not supported", use.node->start);
    }
}

void ScopeBook::finish(const std::vector<Function*>& functions) {
    for (const Use& use : uses_) {
        bind(use, functions);
    }
    // Outer scopes come before inner ones in the list.
    for (Entry& entry : scopes_) {
        Scope& scope = *entry.scope;
        for (Variable* variable : entry.variables) {
            scope.hasShared = scope.hasShared || variable->shared;
            scope.hasGuarded = scope.hasGuarded || variable->guarded;
        }
        const bool outermost = scope.parent == nullptr || scope.parent->function != scope.function;
        scope.ownsEnvironment = outermost || scope.hasShared;
        scope.home = scope.ownsEnvironment ? &scope : scope.parent->home;
        scope.level = scope.parent == nullptr ? 0 : scope.parent->level + (scope.ownsEnvironment ? 1 : 0);
        Scope& home = const_cast<Scope&>(*scope.home);
        for (Variable* variable : entry.variables) {
            variable->slot = home.slots++;
        }
        scope.variables = tree_.arena.list(entry.variables);
        scope.functions = tree_.arena.list(entry.functions);
    }
    for (const Use& use : uses_) {
        if (use.node->variable != nullptr) {
            use.node->outwards = use.scope->scope->level - use.node->variable->scope->level;
        }
    }
    tree_.variableCount = count_;
}

}  // namespace jsteps
