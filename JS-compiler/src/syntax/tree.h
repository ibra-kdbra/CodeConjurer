#pragma once

#include "base/arena.h"
#include "base/budget.h"
#include "base/output.h"
#include "base/source.h"
#include "syntax/token.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace jsteps {

struct Function;
struct Scope;

// ---------------------------------------------------------------- variables

enum class VariableKind : std::uint8_t {
    Var,
    Let,
    Const,
    Function,   // function declaration
    Parameter,  // of a list of plain names; filled before the body starts
    Guarded,    // parameter of any other list; unusable until its turn has come
    Caught,     // name after catch
    SelfName,   // name of a function expression, seen only inside of it
    Arguments,  // the object `arguments`
};

struct Variable {
    const Text* name = nullptr;
    VariableKind kind = VariableKind::Var;
    Position declared;
    const Scope* scope = nullptr;
    // Used by a function inside the one it belongs to, so it may outlive the call.
    bool shared = false;
    // An access may come before the declaration was executed.
    bool guarded = false;
    // Something other than its own declaration mentions it.
    bool used = false;
    // Place in the environment that holds it when the tree is interpreted.
    std::uint32_t slot = 0;
    // Different for every variable of the program.
    std::uint32_t number = 0;
    // Offset in the source from which on it certainly has a value.
    std::uint32_t readyFrom = 0;

    bool isConstant() const { return kind == VariableKind::Const || kind == VariableKind::SelfName; }
    // let, const and the like: unusable before the declaration was executed.
    bool startsUnset() const {
        return kind == VariableKind::Let || kind == VariableKind::Const || kind == VariableKind::Guarded;
    }
};

struct FunctionDeclaration;

struct Scope {
    const Scope* parent = nullptr;
    const Function* function = nullptr;
    Listed<Variable*> variables;
    // Function declarations that get their value when the scope is entered.
    Listed<const FunctionDeclaration*> functions;
    // The interpreter makes an environment of its own for this scope. True for the
    // outermost scope of each function and for scopes with shared variables.
    bool ownsEnvironment = false;
    bool hasShared = false;
    bool hasGuarded = false;
    // Nearest scope, itself included, that owns an environment.
    const Scope* home = nullptr;
    // Number of environments from the outermost one up to `home`.
    std::uint32_t level = 0;
    // For owners: number of slots.
    std::uint32_t slots = 0;
};

// -------------------------------------------------------------------- nodes

enum class NodeKind : std::uint8_t {
    // expressions
    Number,
    String,
    Template,
    Boolean,
    Null,
    Name,
    This,
    Array,
    Object,
    FunctionValue,
    Unary,
    Update,
    Binary,
    Logical,
    Conditional,
    Assignment,
    Access,
    New,
    Sequence,
    Spread,
    // patterns
    ArrayPattern,
    ObjectPattern,
    // statements
    Declaration,
    FunctionDeclaration,
    ExpressionStatement,
    Block,
    Empty,
    If,
    While,
    DoWhile,
    For,
    ForOf,
    ForIn,
    Switch,
    Break,
    Continue,
    Labelled,
    Return,
    Throw,
    Try,
    Debugger,
};

struct Node {
    NodeKind kind;
    Position start;
    Position end;  // behind the last character
};

// Expressions, and the patterns that may stand in place of an assigned name.
struct Expression : Node {
    bool inParentheses = false;
};

struct Statement : Node {};

enum class Operator : std::uint8_t {
    None,
    Add,
    Subtract,
    Multiply,
    Divide,
    Remainder,
    Power,
    ShiftLeft,
    ShiftRight,
    ShiftRightUnsigned,
    BitAnd,
    BitOr,
    BitXor,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    In,
    InstanceOf,
    Equal,
    NotEqual,
    StrictEqual,
    StrictNotEqual,
    And,
    Or,
    Coalesce,
    // with one operand
    Negate,
    ToNumber,
    Not,
    BitNot,
    TypeOf,
    Void,
    Delete,
};

std::string_view spelling(Operator op);
std::string_view nodeName(NodeKind kind);

struct NumberNode : Expression {
    double value;
};

struct StringNode : Expression {
    const Text* value;
};

struct BooleanNode : Expression {
    bool value;
};

struct NameNode : Expression {
    const Text* name;
    // Filled when the scopes are known. Null for a name that no declaration of
    // the program provides; the built-in objects are looked up under it.
    const Variable* variable;
    // Number of environments to go outwards from the place of use.
    std::uint32_t outwards;
    // The variable may have no value yet when the program gets here.
    bool mayBeUnset;
};

struct TemplatePart {
    const Text* text;
    const Text* raw;
    Position start;
    Position end;
};

struct TemplateNode : Expression {
    Listed<TemplatePart> parts;  // one more than values
    Listed<const Expression*> values;
};

struct ArrayNode : Expression {
    Listed<const Expression*> elements;  // null for a hole
};

enum class PropertyForm : std::uint8_t { Value, Shorthand, Method, Spread };

struct Property {
    PropertyForm form;
    const Text* key;             // null for a computed key and for spread
    const Expression* computed;  // null for a fixed key
    const Expression* keyNode;   // the key as written, for display
    const Expression* value;
    Position start;
    Position end;
    bool beforeComma;
};

struct ObjectNode : Expression {
    Listed<Property> properties;
};

struct FunctionNode : Expression {
    const Function* function;
};

struct UnaryNode : Expression {
    Operator op;
    const Expression* operand;
};

struct UpdateNode : Expression {
    bool prefix;
    bool increment;
    Position at;  // of the operator
    const Expression* target;
};

struct Operand {
    Operator op;
    Position at;  // of the operator
    const Expression* value;
    Position end;  // of the expression up to this operand
};

// first op value op value ... with operators of the same precedence, worked off
// from left to right. A long sum is therefore one node and not a deep tree.
struct BinaryNode : Expression {
    const Expression* first;
    Listed<Operand> rest;
};

// The same for one of && || ??.
struct LogicalNode : Expression {
    Operator op;
    const Expression* first;
    Listed<Operand> rest;
};

struct ConditionalNode : Expression {
    const Expression* condition;
    const Expression* yes;
    const Expression* no;
};

struct AssignmentNode : Expression {
    Operator op;  // None for a plain =
    Position at;  // of the operator
    const Expression* target;
    const Expression* value;
};

enum class LinkKind : std::uint8_t { Property, Item, Call };

struct Link {
    LinkKind kind;
    bool optional;                        // written with ?.
    const Text* key;                      // Property
    const Expression* item;               // Item
    Listed<const Expression*> arguments;  // Call
    Position at;                          // where an error of this step is reported
    Position end;
};

// base.key[item](arguments)... in one node. If a link with ?. finds nothing, the
// rest of the links is skipped and the result is undefined.
struct AccessNode : Expression {
    const Expression* base;
    Listed<Link> links;
    bool hasOptional;
};

struct NewNode : Expression {
    const Expression* callee;
    Listed<const Expression*> arguments;
};

struct SequenceNode : Expression {
    Listed<const Expression*> items;
};

struct SpreadNode : Expression {
    const Expression* list;
    bool beforeComma;  // makes it unusable as the rest element of a pattern
};

// One place of a pattern, a parameter or a declared name.
struct Target {
    const Expression* target;    // NameNode, AccessNode or a pattern; null for a hole
    const Expression* fallback;  // value for undefined, or null
    bool rest;                   // written with ...
    Position start;
    Position end;
};

struct ArrayPatternNode : Expression {
    Listed<Target> elements;
};

struct PropertyTarget {
    const Text* key;
    const Expression* computed;
    const Expression* keyNode;
    bool shorthand;
    Position start;
    Target place;
};

struct ObjectPatternNode : Expression {
    Listed<PropertyTarget> properties;
    const Expression* rest;  // target of ...rest, or null
    Position restStart;
};

struct Declarator {
    const Expression* target;
    const Expression* value;  // or null
    Position start;
    Position end;
};

struct DeclarationNode : Statement {
    VariableKind variables;  // Var, Let or Const
    Listed<Declarator> list;
};

struct FunctionDeclaration : Statement {
    const Function* function;
    const Variable* variable;
};

struct ExpressionStatement : Statement {
    const Expression* expression;
    const Text* directive;  // text of a string that stands at the start of a function, or null
};

struct BlockNode : Statement {
    const Scope* scope;
    Listed<const Statement*> body;
};

struct Branch {
    const Expression* condition;
    const Statement* body;
    Position start;
};

// if ... else if ... else ... in one node.
struct IfNode : Statement {
    Listed<Branch> branches;
    const Statement* otherwise;  // or null
};

struct WhileNode : Statement {  // also DoWhile
    const Expression* condition;
    const Statement* body;
};

struct ForNode : Statement {
    const Scope* scope;           // variables of let and const, or null
    const Statement* first;       // DeclarationNode, ExpressionStatement or null
    const Expression* condition;  // or null
    const Expression* update;     // or null
    const Statement* body;
};

struct ForEachNode : Statement {  // ForOf and ForIn
    const Scope* scope;           // or null
    const DeclarationNode* declaration;  // or null if something existing is assigned
    const Expression* target;
    const Expression* list;
    const Statement* body;
};

struct Case {
    const Expression* test;  // null for default
    Listed<const Statement*> body;
    Position start;
    Position end;
};

struct SwitchNode : Statement {
    const Expression* value;
    const Scope* scope;
    Listed<Case> cases;
};

struct JumpNode : Statement {  // Break and Continue
    const Statement* target;   // the loop, switch or labelled statement
    const Text* label;         // or null
    Position labelAt;
    Position labelEnd;
};

struct LabelledNode : Statement {
    const Text* label;
    Position labelEnd;
    const Statement* body;
};

struct ValueStatement : Statement {  // Return and Throw
    const Expression* value;         // or null
};

struct TryNode : Statement {
    const BlockNode* block;
    const Scope* caughtScope;   // scope of the name after catch and of the block behind it
    const Expression* caught;   // name or pattern, or null
    const BlockNode* handler;   // or null
    Position handlerStart;
    const BlockNode* finalizer;  // or null
};

// ---------------------------------------------------------------- functions

// A variable of the body that starts with the value of the parameter it repeats.
struct CopiedParameter {
    const Variable* variable;
    const Variable* parameter;
};

enum class FunctionForm : std::uint8_t { Program, Declaration, Expression, Arrow, Method };

struct Function {
    FunctionForm form = FunctionForm::Program;
    std::uint32_t index = 0;            // in SyntaxTree::functions
    const Text* name = nullptr;         // as shown, may come from the place of definition
    const Text* writtenName = nullptr;  // name written after `function`
    Position nameStart;
    Position nameEnd;
    Position start;
    Position end;
    // Outermost scope of the function. Holds the function's own name for a named
    // function expression, otherwise it is the same as parameterScope.
    const Scope* scope = nullptr;
    const Scope* parameterScope = nullptr;
    // Scope of var and of the outer let and const. The same as parameterScope
    // unless parameters have expressions that could observe the difference.
    const Scope* bodyScope = nullptr;
    Listed<CopiedParameter> copiedParameters;
    Listed<Target> parameters;
    bool plainParameters = true;  // only names, no defaults, patterns or rest
    std::uint32_t length = 0;     // number of parameters before the first default or rest
    const Variable* selfName = nullptr;
    const Variable* arguments = nullptr;  // set if the function uses `arguments`
    // Body: statements, or one expression for a short arrow function.
    Listed<const Statement*> body;
    const Expression* result = nullptr;
    Position bodyStart;
    Position bodyEnd;

    bool isArrow() const { return form == FunctionForm::Arrow; }
    bool canConstruct() const { return form == FunctionForm::Declaration || form == FunctionForm::Expression; }
};

// ----------------------------------------------------------------- program

struct SyntaxTree {
    SyntaxTree(std::shared_ptr<const SourceText> text, std::size_t memory) : source(std::move(text)), budget(memory) {}

    std::shared_ptr<const SourceText> source;
    mutable Budget budget;  // counts what is made from the tree, too
    Arena arena{budget};
    TextTable texts{budget};
    // The program itself is number 0. Inner functions follow their outer ones.
    std::vector<const Function*> functions;
    std::uint32_t variableCount = 0;

    const Function& program() const { return *functions.front(); }
};

// Throws SyntaxFault for the first error in the text, and LimitReached if more
// than `memory` bytes are needed.
std::unique_ptr<SyntaxTree> parseProgram(std::shared_ptr<const SourceText> source, std::size_t memory = kDefaultMemory);

// Levels of nesting (parentheses, blocks, functions, unary operators ...) that a
// program may have.
constexpr std::uint32_t kMaxNesting = 5000;

// The formats of the command `ast`, see docs/formats.md. The second one follows
// the public ESTree description.
void printTree(const SyntaxTree& tree, Output& out);
void printTreeAsJson(const SyntaxTree& tree, Output& out);

// The words an error message uses for an expression that is called or iterated,
// for example `list.map` or `(intermediate value)`.
std::string describe(const Expression& expression);
// The same for what the first `links` links of an access give.
std::string describe(const AccessNode& access, std::size_t links);

}  // namespace jsteps
