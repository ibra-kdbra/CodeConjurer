#pragma once

#include "syntax/tree.h"

#include <cstdint>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace jsteps {

enum class ScopeForm : std::uint8_t {
    Body,          // body of a function, holds its var declarations
    Parameters,    // parameters that need a scope of their own
    SelfName,      // around a named function expression
    Block,         // also loops
    Switch,        // cases can be entered in any order
    CaughtName,    // catch (e) and its block
    CaughtPattern, // catch ({ message })
    CaughtBlock    // block behind such a pattern, whose expressions must not see its names
};

// Collects declarations and uses of names while the program is parsed and
// connects them when all are known.
class ScopeBook {
public:
    explicit ScopeBook(SyntaxTree& tree) : tree_(tree) {}

    const Scope* open(ScopeForm form, const Function* function);
    void close();
    const Scope* current() const { return current_->scope; }

    // Turns the current scope into one for parameters only and opens another one
    // inside of it for the body.
    const Scope* splitBody(const Function* function);
    // Variables of the current body that repeat the name of a parameter, each
    // with the parameter.
    std::vector<CopiedParameter> repeatedParameters() const;

    // Declares a name in the scope the kind belongs to. Throws SyntaxFault if
    // this collides with another declaration.
    Variable* declare(const Text* name, VariableKind kind, Position at);
    void addFunction(const FunctionDeclaration* declaration) { current_->functions.push_back(declaration); }

    // Notes a use. `declares` marks the name in a declaration itself.
    void use(NameNode* node, std::uint32_t offset, bool declares) {
        uses_.push_back({node, current_, offset, declares});
    }

    // Date exists only for the sake of Date.now; this marks a use of that form.
    void allowDate(const NameNode* node) { dates_.insert(node); }

    // Binds all names. Throws SyntaxFault for a standard object that is missing.
    void finish(const std::vector<Function*>& functions);

private:
    struct Entry {
        ScopeForm form;
        std::uint32_t id;
        Entry* parent;
        Entry* body;  // of the function it belongs to; itself for a body
        Scope* scope;
        std::vector<Variable*> variables;
        std::vector<const FunctionDeclaration*> functions;
    };
    struct Use {
        NameNode* node;
        Entry* scope;
        std::uint32_t offset;
        bool declares;
    };

    static std::uint64_t keyOf(const Entry& scope, const Text* name) {
        return (std::uint64_t{scope.id} << 32) | name->id;
    }
    Variable* find(const Entry& scope, const Text* name) const;
    Entry* findOutwards(Entry* from, const Text* name, const std::vector<Function*>& functions);
    Variable* create(Entry& scope, const Text* name, VariableKind kind, Position at);
    Variable* declareVar(const Text* name, Position at);
    Variable* declareInScope(const Text* name, VariableKind kind, Position at);
    void bind(const Use& use, const std::vector<Function*>& functions);

    SyntaxTree& tree_;
    std::deque<Entry> scopes_;
    Entry* current_ = nullptr;
    std::unordered_map<std::uint64_t, Variable*> variables_;
    // Names of var declarations and the blocks they were found in: a let of the
    // same name in one of these blocks is an error.
    std::unordered_set<std::uint64_t> passedBy_;
    std::vector<Use> uses_;
    // Results of long searches in findOutwards.
    std::unordered_map<std::uint64_t, Entry*> found_;
    std::unordered_set<const NameNode*> dates_;
    std::uint32_t count_ = 0;
};

}  // namespace jsteps
