#include "base/fault.h"
#include "base/native_stack.h"
#include "base/numbers.h"
#include "base/unicode.h"
#include "syntax/scopes.h"
#include "syntax/tree.h"

#include <algorithm>
#include <utility>

namespace jsteps {

namespace {

// Operators between two operands with their strength; higher binds tighter.
// The operator ** is not among them because it groups from the right.
struct Infix {
    Operator op;
    int strength;
};

Infix infixOf(Mark mark) {
    switch (mark) {
        case Mark::QuestionQuestion: return {Operator::Coalesce, 1};
        case Mark::OrOr: return {Operator::Or, 2};
        case Mark::AndAnd: return {Operator::And, 3};
        case Mark::Bar: return {Operator::BitOr, 4};
        case Mark::Caret: return {Operator::BitXor, 5};
        case Mark::Ampersand: return {Operator::BitAnd, 6};
        case Mark::Equal: return {Operator::Equal, 7};
        case Mark::NotEqual: return {Operator::NotEqual, 7};
        case Mark::StrictEqual: return {Operator::StrictEqual, 7};
        case Mark::StrictNotEqual: return {Operator::StrictNotEqual, 7};
        case Mark::Less: return {Operator::Less, 8};
        case Mark::LessEqual: return {Operator::LessEqual, 8};
        case Mark::Greater: return {Operator::Greater, 8};
        case Mark::GreaterEqual: return {Operator::GreaterEqual, 8};
        case Mark::KwIn: return {Operator::In, 8};
        case Mark::KwInstanceOf: return {Operator::InstanceOf, 8};
        case Mark::ShiftLeft: return {Operator::ShiftLeft, 9};
        case Mark::ShiftRight: return {Operator::ShiftRight, 9};
        case Mark::ShiftRightUnsigned: return {Operator::ShiftRightUnsigned, 9};
        case Mark::Plus: return {Operator::Add, 10};
        case Mark::Minus: return {Operator::Subtract, 10};
        case Mark::Star: return {Operator::Multiply, 11};
        case Mark::Slash: return {Operator::Divide, 11};
        case Mark::Percent: return {Operator::Remainder, 11};
        default: return {Operator::None, 0};
    }
}

bool isLogical(Operator op) { return op == Operator::And || op == Operator::Or || op == Operator::Coalesce; }

// The operator of an assignment, None for a plain one. Sets `found` to false if
// the mark is no assignment at all.
Operator assignmentOf(Mark mark, bool& found) {
    found = true;
    switch (mark) {
        case Mark::Assign: return Operator::None;
        case Mark::PlusAssign: return Operator::Add;
        case Mark::MinusAssign: return Operator::Subtract;
        case Mark::StarAssign: return Operator::Multiply;
        case Mark::SlashAssign: return Operator::Divide;
        case Mark::PercentAssign: return Operator::Remainder;
        case Mark::StarStarAssign: return Operator::Power;
        case Mark::ShiftLeftAssign: return Operator::ShiftLeft;
        case Mark::ShiftRightAssign: return Operator::ShiftRight;
        case Mark::ShiftRightUnsignedAssign: return Operator::ShiftRightUnsigned;
        case Mark::AndAssign: return Operator::BitAnd;
        case Mark::OrAssign: return Operator::BitOr;
        case Mark::XorAssign: return Operator::BitXor;
        case Mark::AndAndAssign: return Operator::And;
        case Mark::OrOrAssign: return Operator::Or;
        case Mark::QuestionQuestionAssign: return Operator::Coalesce;
        default: found = false; return Operator::None;
    }
}

Operator prefixOf(Mark mark) {
    switch (mark) {
        case Mark::Minus: return Operator::Negate;
        case Mark::Plus: return Operator::ToNumber;
        case Mark::Bang: return Operator::Not;
        case Mark::Tilde: return Operator::BitNot;
        case Mark::KwTypeOf: return Operator::TypeOf;
        case Mark::KwVoid: return Operator::Void;
        case Mark::KwDelete: return Operator::Delete;
        default: return Operator::None;
    }
}

std::string shortened(std::string text) {
    if (text.size() > 60) {
        std::size_t cut = 60;
        while ((static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        text = text.substr(0, cut) + "...";
    }
    return text;
}

class Parser {
public:
    explicit Parser(SyntaxTree& tree)
        : tree_(tree), arena_(tree.arena), list_(readTokens(*tree.source, tree.texts, tree.budget)), book_(tree) {
        findArrows();
    }
    ~Parser() { tree_.budget.giveBack(list_.tokens.capacity() * sizeof(Token)); }
    Parser(const Parser&) = delete;
    Parser& operator=(const Parser&) = delete;

    void run() {
        Function* program = newFunction(FunctionForm::Program);
        program->name = tree_.texts.add(u"<program>");
        program->start = program->bodyStart = Position{1, 1};
        here_.function = program;
        program->scope = program->parameterScope = program->bodyScope = book_.open(ScopeForm::Body, program);
        program->body = parseStatements(true);
        program->end = program->bodyEnd = now().end;
        if (now().kind != TokenKind::End || !list_.problem.empty()) {
            unexpected();
        }
        book_.finish(functions_);
        tree_.functions.assign(functions_.begin(), functions_.end());
    }

private:
    struct Label {
        const Text* name;
        const Statement* node;
        const Statement* loop;  // null if it does not stand directly before a loop
    };

    // What begins anew with every function.
    struct Context {
        Function* function = nullptr;
        std::vector<Label> labels;
        std::size_t waitingLabels = 0;  // last ones that still may belong to a loop
        std::vector<const Statement*> breakTargets;
        std::vector<const Statement*> continueTargets;
        bool noIn = false;  // `in` ends the expression: first part of a for statement
    };

    // ------------------------------------------------------------- tokens

    const Token& now() const { return list_.tokens[at_]; }
    const Token& ahead(std::size_t count) const {
        return list_.tokens[std::min(at_ + count, list_.tokens.size() - 1)];
    }
    bool is(Mark mark) const { return now().mark == mark; }
    bool isName(std::u16string_view name) const {
        return now().kind == TokenKind::Name && now().text->units == name;
    }

    Token take() {
        const Token token = now();
        if (token.kind != TokenKind::End) {
            ++at_;
        }
        previousEnd_ = token.end;
        return token;
    }

    bool accept(Mark mark) {
        if (!is(mark)) {
            return false;
        }
        take();
        return true;
    }

    void expect(Mark mark) {
        if (!accept(mark)) {
            fail("expected '" + std::string(spelling(mark)) + "' but found " + shown(now()));
        }
    }

    [[noreturn]] void fail(const std::string& text, Position at) const { throw SyntaxFault(text, at); }

    // An error at the current token. If the tokens end because of something that
    // is no token, that is the error to report.
    [[noreturn]] void fail(const std::string& text) const {
        failAtProblem();
        fail(text, now().start);
    }

    void failAtProblem() const {
        if (now().kind == TokenKind::End && !list_.problem.empty()) {
            fail(list_.problem, list_.problemAt);
        }
    }

    static std::string shown(const Token& token) {
        switch (token.kind) {
            case TokenKind::End: return "the end of the program";
            case TokenKind::Name: return "the name '" + shortened(token.text->utf8()) + "'";
            case TokenKind::Keyword:
            case TokenKind::Punctuator: return "'" + std::string(spelling(token.mark)) + "'";
            default: return std::string("a ") + kindName(token.kind);
        }
    }

    [[noreturn]] void unexpected() const {
        const Token& token = now();
        const std::string word(spelling(token.mark));
        switch (token.mark) {
            case Mark::KwClass:
            case Mark::KwSuper: fail("classes are not supported");
            case Mark::KwImport:
            case Mark::KwExport: fail("modules are not supported");
            case Mark::KwWith: fail("the statement 'with' is not supported");
            case Mark::KwYield: fail("generators are not supported");
            case Mark::KwEnum:
            case Mark::KwImplements:
            case Mark::KwInterface:
            case Mark::KwLet:
            case Mark::KwPackage:
            case Mark::KwPrivate:
            case Mark::KwProtected:
            case Mark::KwPublic:
            case Mark::KwStatic: fail("'" + word + "' is a reserved word");
            default: break;
        }
        if (at_ > 0 && isAwait(list_.tokens[at_ - 1]) && !token.afterLineEnd &&
            token.kind != TokenKind::Punctuator && token.kind != TokenKind::End) {
            fail("'await' is not supported", list_.tokens[at_ - 1].start);
        }
        std::string found = shown(token);
        for (const char* article : {"the ", "a "}) {
            if (found.rfind(article, 0) == 0) {
                found.erase(0, std::char_traits<char>::length(article));
            }
        }
        fail("unexpected " + found);
    }

    static bool isAwait(const Token& token) {
        return token.kind == TokenKind::Name && token.text->units == u"await";
    }

    Token takeName() {
        if (now().kind == TokenKind::Keyword) {
            fail("'" + std::string(spelling(now().mark)) + "' is a reserved word and cannot be used as a name");
        }
        if (now().kind != TokenKind::Name) {
            fail("expected a name but found " + shown(now()));
        }
        return take();
    }

    // Finds the parentheses that have an arrow behind the closing one.
    void findArrows() {
        const auto& tokens = list_.tokens;
        std::vector<std::size_t> open;
        beforeArrow_.assign(tokens.size(), false);
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            if (tokens[i].mark == Mark::LeftParen) {
                open.push_back(i);
            } else if (tokens[i].mark == Mark::RightParen && !open.empty()) {
                beforeArrow_[open.back()] = tokens[i + 1].mark == Mark::Arrow;
                open.pop_back();
            }
        }
    }

    // Counts one level of nesting for as long as it exists.
    class Level {
    public:
        explicit Level(Parser& parser) : parser_(parser) {
            if (parser_.nesting_ >= kMaxNesting || parser_.stack_.nearlyFull()) {
                parser_.fail("the program is nested too deeply here");
            }
            ++parser_.nesting_;
        }
        ~Level() { --parser_.nesting_; }
        Level(const Level&) = delete;
        Level& operator=(const Level&) = delete;

    private:
        Parser& parser_;
    };

    // Runs a part in which `in` is an ordinary operator again.
    template <class Part>
    auto withIn(Part part) {
        const bool outer = std::exchange(here_.noIn, false);
        auto result = part();
        here_.noIn = outer;
        return result;
    }

    template <class T>
    T* make(NodeKind kind, Position start) {
        T* node = arena_.make<T>();
        node->kind = kind;
        return finish(node, start);
    }

    template <class T>
    T* finish(T* node, Position start) {
        node->start = start;
        node->end = previousEnd_;
        return node;
    }

    Function* newFunction(FunctionForm form) {
        Function* function = arena_.make<Function>();
        function->form = form;
        function->index = static_cast<std::uint32_t>(functions_.size());
        functions_.push_back(function);
        return function;
    }

    // ------------------------------------------------------ names, patterns

    NameNode* makeName(const Token& token, bool declares) {
        auto* node = make<NameNode>(NodeKind::Name, token.start);
        node->end = token.end;
        node->name = token.text;
        book_.use(node, token.offset, declares);
        return node;
    }

    // A name or pattern whose names are declared here.
    const Expression* parseBinding(VariableKind kind) {
        if (is(Mark::LeftBracket)) {
            return parseArrayBinding(kind);
        }
        if (is(Mark::LeftBrace)) {
            return parseObjectBinding(kind);
        }
        const Token name = takeName();
        unready_.push_back(book_.declare(name.text, kind, name.start));
        return makeName(name, true);
    }

    // From here on the variables declared since `first` certainly have a value.
    void markReady(std::size_t first) {
        for (std::size_t i = first; i < unready_.size(); ++i) {
            unready_[i]->readyFrom = now().offset;
        }
        unready_.resize(first);
    }

    // One place of a pattern or of a parameter list: target, default value.
    Target parsePlace(VariableKind kind) {
        Target place{};
        place.start = now().start;
        place.target = parseBinding(kind);
        parseFallback(place);
        return place;
    }

    void parseFallback(Target& place) {
        if (accept(Mark::Assign)) {
            Expression* value = withIn([&] { return parseAssignment(); });
            nameFunction(value, place.target);
            place.fallback = value;
        }
        place.end = previousEnd_;
    }

    const Expression* parseArrayBinding(VariableKind kind) {
        const Level level(*this);
        const Position start = take().start;
        std::vector<Target> elements;
        while (!accept(Mark::RightBracket)) {
            if (is(Mark::Comma)) {
                Target hole{};
                hole.start = hole.end = take().start;
                elements.push_back(hole);
                continue;
            }
            if (is(Mark::Ellipsis)) {
                Target rest{};
                rest.start = take().start;
                rest.rest = true;
                rest.target = parseBinding(kind);
                rest.end = previousEnd_;
                elements.push_back(rest);
                if (!is(Mark::RightBracket)) {
                    fail("the element with ... has to be the last one");
                }
                continue;
            }
            elements.push_back(parsePlace(kind));
            if (!is(Mark::RightBracket)) {
                expect(Mark::Comma);
            }
        }
        auto* node = make<ArrayPatternNode>(NodeKind::ArrayPattern, start);
        node->elements = arena_.list(elements);
        return node;
    }

    const Expression* parseObjectBinding(VariableKind kind) {
        const Level level(*this);
        const Position start = take().start;
        std::vector<PropertyTarget> properties;
        const Expression* rest = nullptr;
        Position restStart;
        while (!accept(Mark::RightBrace)) {
            if (is(Mark::Ellipsis)) {
                restStart = take().start;
                const Token name = takeName();
                unready_.push_back(book_.declare(name.text, kind, name.start));
                rest = makeName(name, true);
                if (!is(Mark::RightBrace)) {
                    fail("the element with ... has to be the last one");
                }
                continue;
            }
            PropertyTarget item{};
            item.start = now().start;
            const Token first = now();
            parseKey(item.key, item.computed, item.keyNode);
            if (item.key != nullptr) {
                refuseProto(item.key, first.start);
            }
            if (accept(Mark::Colon)) {
                item.place = parsePlace(kind);
            } else if (first.kind == TokenKind::Name) {
                item.shorthand = true;
                item.place.start = first.start;
                unready_.push_back(book_.declare(first.text, kind, first.start));
                item.place.target = makeName(first, true);
                parseFallback(item.place);
            } else {
                unexpected();
            }
            properties.push_back(item);
            if (!is(Mark::RightBrace)) {
                expect(Mark::Comma);
            }
        }
        auto* node = make<ObjectPatternNode>(NodeKind::ObjectPattern, start);
        node->properties = arena_.list(properties);
        node->rest = rest;
        node->restStart = restStart;
        return node;
    }

    // Turns an expression that was read before `=`, `of` or `in` into the target
    // of an assignment, or reports that this is not possible.
    const Expression* toTarget(const Expression* expression, bool allowPattern = true) {
        switch (expression->kind) {
            case NodeKind::Name: {
                const Text* name = static_cast<const NameNode*>(expression)->name;
                if (name->units == u"eval" || name->units == u"arguments") {
                    fail("'" + name->utf8() + "' cannot be declared or assigned", expression->start);
                }
                return expression;
            }
            case NodeKind::Access: {
                const auto* access = static_cast<const AccessNode*>(expression);
                if (access->hasOptional || access->links.back().kind == LinkKind::Call) {
                    break;
                }
                return expression;
            }
            case NodeKind::Array:
                if (allowPattern && !expression->inParentheses) {
                    return toArrayPattern(static_cast<const ArrayNode*>(expression));
                }
                break;
            case NodeKind::Object:
                if (allowPattern && !expression->inParentheses) {
                    return toObjectPattern(static_cast<const ObjectNode*>(expression));
                }
                break;
            case NodeKind::ArrayPattern:
            case NodeKind::ObjectPattern: return expression;
            default: break;
        }
        fail("only a variable, a property or a pattern can be assigned", expression->start);
    }

    Target toPlace(const Expression* expression) {
        Target place{};
        place.start = expression->start;
        place.end = expression->end;
        if (expression->kind == NodeKind::Assignment && !expression->inParentheses) {
            const auto* assignment = static_cast<const AssignmentNode*>(expression);
            if (assignment->op == Operator::None) {
                place.target = assignment->target;
                place.fallback = assignment->value;
                return place;
            }
        }
        place.target = toTarget(expression);
        return place;
    }

    const Expression* toArrayPattern(const ArrayNode* array) {
        std::vector<Target> elements;
        for (std::size_t i = 0; i < array->elements.size(); ++i) {
            const Expression* element = array->elements[i];
            if (element == nullptr) {
                Target hole{};
                hole.start = hole.end = array->start;
                elements.push_back(hole);
            } else if (element->kind == NodeKind::Spread) {
                const auto* spread = static_cast<const SpreadNode*>(element);
                if (i + 1 != array->elements.size() || spread->beforeComma) {
                    fail("the element with ... has to be the last one", element->start);
                }
                Target rest{};
                rest.start = element->start;
                rest.end = element->end;
                rest.rest = true;
                rest.target = toTarget(spread->list);
                elements.push_back(rest);
            } else {
                elements.push_back(toPlace(element));
            }
        }
        auto* node = arena_.make<ArrayPatternNode>();
        node->kind = NodeKind::ArrayPattern;
        node->start = array->start;
        node->end = array->end;
        node->elements = arena_.list(elements);
        return node;
    }

    const Expression* toObjectPattern(const ObjectNode* object) {
        std::vector<PropertyTarget> properties;
        auto* node = arena_.make<ObjectPatternNode>();
        for (std::size_t i = 0; i < object->properties.size(); ++i) {
            const Property& property = object->properties[i];
            if (property.form == PropertyForm::Method) {
                fail("a method cannot be assigned", property.start);
            }
            if (property.form == PropertyForm::Spread) {
                if (i + 1 != object->properties.size() || property.beforeComma) {
                    fail("the element with ... has to be the last one", property.start);
                }
                node->rest = toTarget(property.value, false);
                node->restStart = property.start;
                continue;
            }
            if (property.key != nullptr) {
                refuseProto(property.key, property.start);
            }
            PropertyTarget item{};
            item.key = property.key;
            item.computed = property.computed;
            item.keyNode = property.keyNode;
            item.shorthand = property.form == PropertyForm::Shorthand;
            item.start = property.start;
            item.place = toPlace(property.value);
            properties.push_back(item);
        }
        node->kind = NodeKind::ObjectPattern;
        node->start = object->start;
        node->end = object->end;
        node->properties = arena_.list(properties);
        return node;
    }

    // A function without a name of its own takes the name of what it is given to.
    void nameFunction(const Expression* value, const Expression* target) {
        if (target->kind == NodeKind::Name && !target->inParentheses) {
            nameFunction(value, static_cast<const NameNode*>(target)->name);
        }
    }

    void nameFunction(const Expression* value, const Text* name) {
        if (value->kind == NodeKind::FunctionValue) {
            Function* function = functions_[static_cast<const FunctionNode*>(value)->function->index];
            if (function->name == nullptr) {
                function->name = name;
            }
        }
    }

    // --------------------------------------------------------- statements

    // Statements up to a closing brace, `case`, `default` or the end.
    Listed<const Statement*> parseStatements(bool startOfFunction = false) {
        std::vector<const Statement*> statements;
        bool directives = startOfFunction;
        while (now().kind != TokenKind::End && !is(Mark::RightBrace) && !is(Mark::KwCase) && !is(Mark::KwDefault)) {
            const Token first = now();
            Statement* statement = parseStatement(true);
            directives = directives && first.kind == TokenKind::String && markDirective(statement, first);
            statements.push_back(statement);
        }
        return arena_.list(statements);
    }

    bool markDirective(Statement* statement, const Token& first) {
        auto* node = static_cast<ExpressionStatement*>(statement);
        if (node->expression->kind != NodeKind::String || node->expression->inParentheses) {
            return false;
        }
        const std::string_view raw = tree_.source->text().substr(first.offset + 1, first.length - 2);
        if (raw == "use strict" && !here_.function->plainParameters) {
            fail("'use strict' cannot be used in a function with default values, patterns or rest parameters",
                 statement->start);
        }
        node->directive = tree_.texts.add(toUtf16(raw));
        return true;
    }

    // `inList` is false for the body of if, while and the like, where no
    // declaration is allowed.
    Statement* parseStatement(bool inList) {
        const Level level(*this);
        const Token& token = now();
        if (token.kind == TokenKind::Name) {
            if (ahead(1).mark == Mark::Colon) {
                return parseLabelled();
            }
            failAtAsync();
        }
        const bool isLoop = token.mark == Mark::KwFor || token.mark == Mark::KwWhile || token.mark == Mark::KwDo;
        if (!isLoop) {
            here_.waitingLabels = 0;
        }
        const Position start = token.start;
        switch (token.mark) {
            case Mark::LeftBrace: return parseBlock();
            case Mark::Semicolon: take(); return make<Statement>(NodeKind::Empty, start);
            case Mark::KwVar:
            case Mark::KwLet:
            case Mark::KwConst: return parseDeclaration(inList);
            case Mark::KwFunction:
                if (!inList) {
                    fail("a function cannot be declared here; put it into braces");
                }
                return parseFunctionDeclaration();
            case Mark::KwIf: return parseIf();
            case Mark::KwWhile: return parseWhile();
            case Mark::KwDo: return parseDoWhile();
            case Mark::KwFor: return parseFor();
            case Mark::KwSwitch: return parseSwitch();
            case Mark::KwBreak:
            case Mark::KwContinue: return parseJump();
            case Mark::KwReturn: return parseReturn();
            case Mark::KwThrow: return parseThrow();
            case Mark::KwTry: return parseTry();
            case Mark::KwDebugger:
                take();
                endStatement();
                return make<Statement>(NodeKind::Debugger, start);
            case Mark::KwCatch:
            case Mark::KwFinally: fail("'" + std::string(spelling(token.mark)) + "' without 'try'");
            case Mark::KwElse: fail("'else' without 'if'");
            default: break;
        }
        const Expression* expression = parseExpression();
        endStatement();
        auto* statement = make<ExpressionStatement>(NodeKind::ExpressionStatement, start);
        statement->expression = expression;
        return statement;
    }

    void failAtAsync() const {
        const Token& next = ahead(1);
        if (isName(u"async") && !next.afterLineEnd &&
            (next.mark == Mark::KwFunction || (next.kind == TokenKind::Name && ahead(2).mark == Mark::Arrow) ||
             (next.mark == Mark::LeftParen && beforeArrow_[at_ + 1]))) {
            fail("async functions are not supported");
        }
    }

    // The end of a statement: a semicolon, or a place where one is inserted.
    void endStatement() {
        if (accept(Mark::Semicolon) || is(Mark::RightBrace)) {
            return;
        }
        if (now().kind == TokenKind::End) {
            failAtProblem();
        } else if (!now().afterLineEnd) {
            unexpected();
        }
    }

    // { statements } in a scope that is already open.
    BlockNode* parseBraces(const Scope* scope) {
        const Position start = now().start;
        auto* block = make<BlockNode>(NodeKind::Block, start);
        expect(Mark::LeftBrace);
        block->scope = scope;
        block->body = parseStatements();
        closeBrace(start);
        return finish(block, start);
    }

    void closeBrace(Position opened) {
        if (now().kind == TokenKind::End) {
            fail("the '{' in line " + std::to_string(opened.line) + ", column " + std::to_string(opened.column) +
                 " is never closed");
        }
        if (!is(Mark::RightBrace)) {
            unexpected();
        }
        take();
    }

    BlockNode* parseBlock(ScopeForm form = ScopeForm::Block) {
        const Scope* scope = book_.open(form, here_.function);
        BlockNode* block = parseBraces(scope);
        book_.close();
        return block;
    }

    Statement* parseLabelled() {
        const Token label = take();
        take();
        for (const Label& other : here_.labels) {
            if (other.name == label.text) {
                fail("the label '" + shortened(label.text->utf8()) + "' is already in use here", label.start);
            }
        }
        if (is(Mark::KwFunction)) {
            fail("a function cannot be declared behind a label");
        }
        auto* node = make<LabelledNode>(NodeKind::Labelled, label.start);
        node->label = label.text;
        node->labelEnd = label.end;
        here_.labels.push_back({label.text, node, nullptr});
        ++here_.waitingLabels;
        node->body = parseStatement(false);
        here_.labels.pop_back();
        return finish(node, label.start);
    }

    // The body of a loop, which is the target of break and continue in it.
    const Statement* parseLoopBody(const Statement* loop) {
        for (std::size_t i = 0; i < here_.waitingLabels; ++i) {
            here_.labels[here_.labels.size() - 1 - i].loop = loop;
        }
        here_.waitingLabels = 0;
        here_.breakTargets.push_back(loop);
        here_.continueTargets.push_back(loop);
        const Statement* body = parseStatement(false);
        here_.breakTargets.pop_back();
        here_.continueTargets.pop_back();
        return body;
    }

    static VariableKind kindOf(Mark mark) {
        return mark == Mark::KwVar ? VariableKind::Var : mark == Mark::KwLet ? VariableKind::Let : VariableKind::Const;
    }

    Statement* parseDeclaration(bool allowLexical) {
        const Token word = take();
        const VariableKind kind = kindOf(word.mark);
        if (kind != VariableKind::Var && !allowLexical) {
            fail("'" + std::string(spelling(word.mark)) + "' cannot be used here; put it into braces", word.start);
        }
        std::vector<Declarator> list;
        do {
            list.push_back(parseDeclarator(kind));
        } while (accept(Mark::Comma));
        endStatement();
        return makeDeclaration(word.start, kind, list);
    }

    DeclarationNode* makeDeclaration(Position start, VariableKind kind, const std::vector<Declarator>& list) {
        auto* node = make<DeclarationNode>(NodeKind::Declaration, start);
        node->variables = kind;
        node->list = arena_.list(list);
        return node;
    }

    Declarator parseDeclarator(VariableKind kind) {
        const std::size_t firstNew = unready_.size();
        Declarator item{};
        item.start = now().start;
        item.target = parseBinding(kind);
        parseInitialValue(item, kind, firstNew);
        return item;
    }

    void parseInitialValue(Declarator& item, VariableKind kind, std::size_t firstNew) {
        if (accept(Mark::Assign)) {
            Expression* value = parseAssignment();
            nameFunction(value, item.target);
            item.value = value;
        } else if (kind == VariableKind::Const) {
            fail("a constant needs a value");
        } else if (item.target->kind != NodeKind::Name) {
            fail("a pattern needs a value");
        }
        item.end = previousEnd_;
        markReady(firstNew);
    }

    Statement* parseFunctionDeclaration() {
        const Token word = take();
        if (is(Mark::Star)) {
            fail("generators are not supported");
        }
        const Token name = takeName();
        Function* function = newFunction(FunctionForm::Declaration);
        setWrittenName(function, name);
        auto* node = make<FunctionDeclaration>(NodeKind::FunctionDeclaration, word.start);
        node->variable = book_.declare(name.text, VariableKind::Function, name.start);
        node->function = function;
        book_.addFunction(node);
        parseFunctionRest(function, word.start);
        return finish(node, word.start);
    }

    static void setWrittenName(Function* function, const Token& name) {
        function->name = function->writtenName = name.text;
        function->nameStart = name.start;
        function->nameEnd = name.end;
    }

    const Expression* parseCondition() {
        expect(Mark::LeftParen);
        const Expression* condition = parseExpression();
        expect(Mark::RightParen);
        return condition;
    }

    Statement* parseIf() {
        auto* node = make<IfNode>(NodeKind::If, now().start);
        const Position start = now().start;
        std::vector<Branch> branches;
        for (;;) {
            Branch branch{};
            branch.start = take().start;
            branch.condition = parseCondition();
            branch.body = parseStatement(false);
            branches.push_back(branch);
            if (!accept(Mark::KwElse)) {
                break;
            }
            if (!is(Mark::KwIf)) {
                node->otherwise = parseStatement(false);
                break;
            }
        }
        node->branches = arena_.list(branches);
        return finish(node, start);
    }

    Statement* parseWhile() {
        const Position start = take().start;
        auto* node = make<WhileNode>(NodeKind::While, start);
        node->condition = parseCondition();
        node->body = parseLoopBody(node);
        return finish(node, start);
    }

    Statement* parseDoWhile() {
        const Position start = take().start;
        auto* node = make<WhileNode>(NodeKind::DoWhile, start);
        node->body = parseLoopBody(node);
        expect(Mark::KwWhile);
        node->condition = parseCondition();
        accept(Mark::Semicolon);  // may be missing here even without a line end
        return finish(node, start);
    }

    Statement* parseFor() {
        const Position start = take().start;
        if (isName(u"await")) {
            fail("'await' is not supported");
        }
        expect(Mark::LeftParen);
        const Token first = now();
        switch (first.mark) {
            case Mark::KwVar:
            case Mark::KwLet:
            case Mark::KwConst: return parseForDeclaration(start);
            case Mark::Semicolon: return parseForRest(start, nullptr, nullptr);
            default: break;
        }
        failAtAsync();
        // The standard excludes these two words, because an async arrow function
        // could begin like this.
        const Token& second = ahead(1);
        if (isName(u"async") && second.kind == TokenKind::Name && second.text->units == u"of") {
            fail("'async' in front of 'of' has to stand between parentheses");
        }
        const Position outer = std::exchange(cover_, Position{});
        here_.noIn = true;
        const Expression* expression = parseExpressionItems();
        here_.noIn = false;
        if (is(Mark::KwIn) || isName(u"of")) {
            const Expression* target = toTarget(expression);
            cover_ = outer;
            return parseForEachRest(start, nullptr, nullptr, target, unready_.size());
        }
        failAtCover();
        cover_ = outer;
        auto* statement = make<ExpressionStatement>(NodeKind::ExpressionStatement, first.start);
        statement->expression = expression;
        return parseForRest(start, nullptr, statement);
    }

    Statement* parseForDeclaration(Position start) {
        const Token word = take();
        const VariableKind kind = kindOf(word.mark);
        const Scope* scope = kind == VariableKind::Var ? nullptr : book_.open(ScopeForm::Block, here_.function);
        const std::size_t firstNew = unready_.size();
        std::vector<Declarator> list(1);
        list[0].start = now().start;
        list[0].target = parseBinding(kind);
        list[0].end = previousEnd_;
        Statement* node;
        if (is(Mark::KwIn) || isName(u"of")) {
            const DeclarationNode* declaration = makeDeclaration(word.start, kind, list);
            node = parseForEachRest(start, scope, declaration, list[0].target, firstNew);
        } else {
            here_.noIn = true;
            parseInitialValue(list[0], kind, firstNew);
            while (accept(Mark::Comma)) {
                list.push_back(parseDeclarator(kind));
            }
            here_.noIn = false;
            node = parseForRest(start, scope, makeDeclaration(word.start, kind, list));
        }
        if (scope != nullptr) {
            book_.close();
        }
        return node;
    }

    Statement* parseForRest(Position start, const Scope* scope, const Statement* first) {
        auto* node = make<ForNode>(NodeKind::For, start);
        node->scope = scope;
        node->first = first;
        expect(Mark::Semicolon);
        if (!is(Mark::Semicolon)) {
            node->condition = parseExpression();
        }
        expect(Mark::Semicolon);
        if (!is(Mark::RightParen)) {
            node->update = parseExpression();
        }
        expect(Mark::RightParen);
        node->body = parseLoopBody(node);
        return finish(node, start);
    }

    Statement* parseForEachRest(Position start, const Scope* scope, const DeclarationNode* declaration,
                                const Expression* target, std::size_t firstNew) {
        const bool isIn = is(Mark::KwIn);
        take();
        auto* node = make<ForEachNode>(isIn ? NodeKind::ForIn : NodeKind::ForOf, start);
        node->scope = scope;
        node->declaration = declaration;
        node->target = target;
        node->list = isIn ? parseExpression() : parseAssignment();
        markReady(firstNew);
        expect(Mark::RightParen);
        node->body = parseLoopBody(node);
        return finish(node, start);
    }

    Statement* parseSwitch() {
        const Position start = take().start;
        auto* node = make<SwitchNode>(NodeKind::Switch, start);
        node->value = parseCondition();
        node->scope = book_.open(ScopeForm::Switch, here_.function);
        const Position opened = now().start;
        expect(Mark::LeftBrace);
        here_.breakTargets.push_back(node);
        std::vector<Case> cases;
        bool hasDefault = false;
        while (is(Mark::KwCase) || is(Mark::KwDefault)) {
            Case item{};
            item.start = now().start;
            if (take().mark == Mark::KwCase) {
                item.test = parseExpression();
            } else if (std::exchange(hasDefault, true)) {
                fail("there can be only one 'default' in a switch", item.start);
            }
            expect(Mark::Colon);
            item.body = parseStatements();
            item.end = previousEnd_;
            cases.push_back(item);
        }
        closeBrace(opened);
        here_.breakTargets.pop_back();
        book_.close();
        node->cases = arena_.list(cases);
        return finish(node, start);
    }

    Statement* parseJump() {
        const Token word = take();
        const bool isBreak = word.mark == Mark::KwBreak;
        auto* node = make<JumpNode>(isBreak ? NodeKind::Break : NodeKind::Continue, word.start);
        if (now().kind == TokenKind::Name && !now().afterLineEnd) {
            const Token name = take();
            node->label = name.text;
            node->labelAt = name.start;
            node->labelEnd = name.end;
            for (const Label& label : here_.labels) {
                if (label.name == name.text) {
                    node->target = isBreak ? label.node : label.loop;
                    if (node->target == nullptr) {
                        fail("'continue' needs the label of a loop", name.start);
                    }
                }
            }
            if (node->target == nullptr) {
                fail("there is no label '" + shortened(name.text->utf8()) + "' around this statement", name.start);
            }
        } else {
            const auto& targets = isBreak ? here_.breakTargets : here_.continueTargets;
            if (targets.empty()) {
                fail(isBreak ? "'break' outside of a loop or switch" : "'continue' outside of a loop", word.start);
            }
            node->target = targets.back();
        }
        endStatement();
        return finish(node, word.start);
    }

    Statement* parseReturn() {
        const Position start = take().start;
        if (here_.function->form == FunctionForm::Program) {
            fail("'return' outside of a function", start);
        }
        auto* node = make<ValueStatement>(NodeKind::Return, start);
        const Token& next = now();
        if (next.mark != Mark::Semicolon && next.mark != Mark::RightBrace && next.kind != TokenKind::End &&
            !next.afterLineEnd) {
            node->value = parseExpression();
        }
        endStatement();
        return finish(node, start);
    }

    Statement* parseThrow() {
        const Position start = take().start;
        if (now().afterLineEnd && now().kind != TokenKind::End) {
            fail("the value to throw has to start in the same line", start);
        }
        auto* node = make<ValueStatement>(NodeKind::Throw, start);
        node->value = parseExpression();
        endStatement();
        return finish(node, start);
    }

    Statement* parseTry() {
        const Position start = take().start;
        auto* node = make<TryNode>(NodeKind::Try, start);
        node->block = parseBlock();
        if (is(Mark::KwCatch)) {
            node->handlerStart = take().start;
            ScopeForm form = ScopeForm::Block;
            const bool hasName = accept(Mark::LeftParen);
            if (hasName) {
                form = now().kind == TokenKind::Name ? ScopeForm::CaughtName : ScopeForm::CaughtPattern;
            }
            node->caughtScope = book_.open(form, here_.function);
            if (hasName) {
                const std::size_t firstNew = unready_.size();
                node->caught = parseBinding(form == ScopeForm::CaughtName ? VariableKind::Caught : VariableKind::Let);
                markReady(firstNew);
                expect(Mark::RightParen);
            }
            node->handler = form == ScopeForm::CaughtPattern ? parseBlock(ScopeForm::CaughtBlock) : parseBraces(nullptr);
            book_.close();
        }
        if (accept(Mark::KwFinally)) {
            node->finalizer = parseBlock();
        } else if (node->handler == nullptr) {
            fail("expected 'catch' or 'finally' but found " + shown(now()));
        }
        return finish(node, start);
    }

    // ---------------------------------------------------------- functions

    // Parameters and body behind `function name`, or behind the key of a method.
    void parseFunctionRest(Function* function, Position start) {
        const Context outer = enter(function);
        const bool namesItself = function->form == FunctionForm::Expression && function->writtenName != nullptr;
        if (namesItself) {
            function->scope = book_.open(ScopeForm::SelfName, function);
            function->selfName = book_.declare(function->writtenName, VariableKind::SelfName, function->nameStart);
        }
        function->parameterScope = book_.open(ScopeForm::Body, function);
        if (!namesItself) {
            function->scope = function->parameterScope;
        }
        expect(Mark::LeftParen);
        parseParameters(function);
        parseBody(function);
        if (namesItself) {
            book_.close();
        }
        function->start = start;
        function->end = previousEnd_;
        here_ = outer;
    }

    Context enter(Function* function) {
        Context fresh;
        fresh.function = function;
        return std::exchange(here_, std::move(fresh));
    }

    // The parameters behind the opening parenthesis, and the closing one.
    void parseParameters(Function* function) {
        std::vector<Target> places;
        std::vector<Variable*> variables;
        bool counting = true;
        while (!accept(Mark::RightParen)) {
            const std::size_t firstNew = unready_.size();
            Target place{};
            if (is(Mark::Ellipsis)) {
                place.start = take().start;
                place.rest = true;
                place.target = parseBinding(VariableKind::Parameter);
                place.end = previousEnd_;
                if (!is(Mark::RightParen)) {
                    fail("the parameter with ... has to be the last one");
                }
            } else {
                place = parsePlace(VariableKind::Parameter);
                if (!is(Mark::RightParen)) {
                    expect(Mark::Comma);
                }
            }
            counting = counting && !place.rest && place.fallback == nullptr;
            function->length += counting ? 1 : 0;
            function->plainParameters = function->plainParameters && counting && place.target->kind == NodeKind::Name;
            variables.insert(variables.end(), unready_.begin() + static_cast<std::ptrdiff_t>(firstNew), unready_.end());
            markReady(firstNew);
            places.push_back(place);
        }
        if (!function->plainParameters) {
            for (Variable* variable : variables) {
                variable->kind = VariableKind::Guarded;
            }
        }
        function->parameters = arena_.list(places);
    }

    // The body in braces. Closes the scopes of parameters and body.
    void parseBody(Function* function) {
        function->bodyScope = function->parameterScope;
        const bool split = !function->plainParameters;
        if (split) {
            function->bodyScope = book_.splitBody(function);
        }
        function->bodyStart = now().start;
        const Position opened = now().start;
        expect(Mark::LeftBrace);
        function->body = parseStatements(true);
        closeBrace(opened);
        function->bodyEnd = previousEnd_;
        if (split) {
            function->copiedParameters = arena_.list(book_.repeatedParameters());
            book_.close();
        }
        book_.close();
    }

    bool isArrowAhead() const {
        return (now().kind == TokenKind::Name && ahead(1).mark == Mark::Arrow) ||
               (is(Mark::LeftParen) && beforeArrow_[at_]);
    }

    Expression* parseArrow() {
        const Position start = now().start;
        Function* function = newFunction(FunctionForm::Arrow);
        const bool noIn = here_.noIn;
        const Context outer = enter(function);
        function->scope = function->parameterScope = book_.open(ScopeForm::Body, function);
        if (now().kind == TokenKind::Name) {
            Target place{};
            place.start = now().start;
            place.target = parseBinding(VariableKind::Parameter);
            place.end = previousEnd_;
            markReady(unready_.size() - 1);
            function->parameters = arena_.list(std::vector<Target>{place});
            function->length = 1;
        } else {
            take();
            parseParameters(function);
        }
        if (now().afterLineEnd) {
            fail("there cannot be a line end before '=>'");
        }
        expect(Mark::Arrow);
        if (is(Mark::LeftBrace)) {
            parseBody(function);
        } else {
            function->bodyScope = function->parameterScope;
            here_.noIn = noIn;
            function->bodyStart = now().start;
            function->result = parseAssignment();
            function->bodyEnd = previousEnd_;
            book_.close();
        }
        function->start = start;
        function->end = previousEnd_;
        here_ = outer;
        auto* node = make<FunctionNode>(NodeKind::FunctionValue, start);
        node->function = function;
        return node;
    }

    // -------------------------------------------------------- expressions

    // While an array or object literal is read it is not known whether it is
    // going to be a pattern. `{ a = 1 }` is only right in a pattern: its place is
    // kept in cover_ until that is decided.
    void failAtCover() const {
        if (cover_.known()) {
            fail("a default value is only allowed in a pattern", cover_);
        }
    }

    Expression* parseExpression() {
        const Position outer = std::exchange(cover_, Position{});
        Expression* expression = parseExpressionItems();
        failAtCover();
        cover_ = outer;
        return expression;
    }

    Expression* parseExpressionItems() {
        const Position start = now().start;
        Expression* first = parseElement();
        if (!is(Mark::Comma)) {
            return first;
        }
        std::vector<const Expression*> items{first};
        while (accept(Mark::Comma)) {
            items.push_back(parseElement());
        }
        failAtCover();
        auto* node = make<SequenceNode>(NodeKind::Sequence, start);
        node->items = arena_.list(items);
        return node;
    }

    Expression* parseAssignment() {
        const Position outer = std::exchange(cover_, Position{});
        Expression* expression = parseElement();
        failAtCover();
        cover_ = outer;
        return expression;
    }

    // An assignment, a conditional or anything stronger. Leaves the decision
    // about cover_ to the caller if the result may still become a pattern.
    Expression* parseElement() {
        const Level level(*this);
        if (isArrowAhead()) {
            return parseArrow();
        }
        failAtAsync();
        const Position outer = std::exchange(cover_, Position{});
        const Position start = now().start;
        Expression* left = parseConditional();
        bool isAssignment = false;
        const Operator op = assignmentOf(now().mark, isAssignment);
        if (!isAssignment) {
            if ((left->kind != NodeKind::Array && left->kind != NodeKind::Object) || left->inParentheses) {
                failAtCover();
            }
            cover_ = outer.known() ? outer : cover_;
            return left;
        }
        const Expression* target = toTarget(left, op == Operator::None);
        cover_ = outer;
        const Position at = take().start;
        Expression* value = parseAssignment();
        if (op == Operator::None || isLogical(op)) {
            nameFunction(value, target);
        }
        auto* node = make<AssignmentNode>(NodeKind::Assignment, start);
        node->op = op;
        node->at = at;
        node->target = target;
        node->value = value;
        return node;
    }

    Expression* parseConditional() {
        const Position start = now().start;
        Expression* condition = parseInfix(1);
        if (!accept(Mark::Question)) {
            return condition;
        }
        const Expression* yes = withIn([&] { return parseAssignment(); });
        expect(Mark::Colon);
        const Expression* no = parseAssignment();
        auto* node = make<ConditionalNode>(NodeKind::Conditional, start);
        node->condition = condition;
        node->yes = yes;
        node->no = no;
        return node;
    }

    Infix infixNow() const {
        if (here_.noIn && is(Mark::KwIn)) {
            return {Operator::None, 0};
        }
        return infixOf(now().mark);
    }

    // Reads operators of at least the given strength. Those of equal strength
    // that follow each other end up in one node.
    Expression* parseInfix(int weakest) {
        const Position start = now().start;
        Expression* left = parsePower();
        for (;;) {
            const Infix infix = infixNow();
            if (infix.strength < weakest || infix.op == Operator::None) {
                return left;
            }
            const bool logical = isLogical(infix.op);
            if (logical) {
                checkMixture(infix.op, left);
            }
            std::vector<Operand> rest;
            while (infixNow().strength == infix.strength && infixNow().op != Operator::None) {
                Operand operand{};
                operand.op = infixNow().op;
                operand.at = take().start;
                const Expression* value = parseInfix(infix.strength + 1);
                if (logical) {
                    checkMixture(infix.op, value);
                }
                operand.value = value;
                operand.end = previousEnd_;
                rest.push_back(operand);
            }
            if (logical) {
                auto* node = make<LogicalNode>(NodeKind::Logical, start);
                node->op = infix.op;
                node->first = left;
                node->rest = arena_.list(rest);
                left = node;
            } else {
                auto* node = make<BinaryNode>(NodeKind::Binary, start);
                node->first = left;
                node->rest = arena_.list(rest);
                left = node;
            }
        }
    }

    // ?? may not stand next to && or || without parentheses.
    void checkMixture(Operator op, const Expression* operand) const {
        if (operand->kind == NodeKind::Logical && !operand->inParentheses &&
            (op == Operator::Coalesce) != (static_cast<const LogicalNode*>(operand)->op == Operator::Coalesce)) {
            fail("'?" "?' together with '&&' or '||' needs parentheses", operand->start);
        }
    }

    Expression* parsePower() {
        const Position start = now().start;
        Expression* left = parseUnary();
        if (!is(Mark::StarStar)) {
            return left;
        }
        if (left->kind == NodeKind::Unary && !left->inParentheses) {
            fail("the left side of '**' needs parentheses because of the operator before it", start);
        }
        const Level level(*this);
        Operand operand{};
        operand.op = Operator::Power;
        operand.at = take().start;
        operand.value = parsePower();
        operand.end = previousEnd_;
        auto* node = make<BinaryNode>(NodeKind::Binary, start);
        node->first = left;
        node->rest = arena_.list(std::vector<Operand>{operand});
        return node;
    }

    Expression* parseUnary() {
        const Position start = now().start;
        const Mark mark = now().mark;
        if (mark == Mark::PlusPlus || mark == Mark::MinusMinus) {
            const Level level(*this);
            take();
            return makeUpdate(start, start, true, mark, parseUnary());
        }
        const Operator op = prefixOf(mark);
        if (op == Operator::None) {
            return parsePostfix();
        }
        const Level level(*this);
        take();
        const Expression* operand = parseUnary();
        if (op == Operator::Delete && operand->kind == NodeKind::Name) {
            fail("a variable cannot be deleted", operand->start);
        }
        auto* node = make<UnaryNode>(NodeKind::Unary, start);
        node->op = op;
        node->operand = operand;
        return node;
    }

    Expression* makeUpdate(Position start, Position at, bool prefix, Mark mark, const Expression* target) {
        target = toTarget(target, false);
        auto* node = make<UpdateNode>(NodeKind::Update, start);
        node->prefix = prefix;
        node->increment = mark == Mark::PlusPlus;
        node->at = at;
        node->target = target;
        return node;
    }

    Expression* parsePostfix() {
        const Position start = now().start;
        Expression* operand = parseAccess();
        const Token next = now();
        if ((next.mark == Mark::PlusPlus || next.mark == Mark::MinusMinus) && !next.afterLineEnd) {
            take();
            return makeUpdate(start, next.start, false, next.mark, operand);
        }
        return operand;
    }

    // Something with any number of .name, [item] and (arguments) behind it.
    Expression* parseAccess() {
        const Position start = now().start;
        Expression* base = is(Mark::KwNew) ? parseNew() : parsePrimary();
        std::vector<Link> links;
        bool hasOptional = false;
        for (;;) {
            Link link{};
            if (is(Mark::QuestionDot)) {
                take();
                link.optional = hasOptional = true;
                if (!is(Mark::LeftBracket) && !is(Mark::LeftParen)) {
                    parsePropertyLink(link);
                    links.push_back(link);
                    continue;
                }
            }
            if (is(Mark::Dot)) {
                take();
                parsePropertyLink(link);
            } else if (is(Mark::LeftBracket)) {
                parseItemLink(link);
            } else if (is(Mark::LeftParen)) {
                link.kind = LinkKind::Call;
                if (links.empty()) {
                    link.at = base->start;
                } else {
                    link.at = links.back().kind == LinkKind::Call ? now().start : links.back().at;
                }
                link.arguments = parseArguments();
                link.end = previousEnd_;
            } else {
                failAtTag();
                break;
            }
            links.push_back(link);
        }
        return makeAccess(base, links, hasOptional, start);
    }

    Expression* makeAccess(Expression* base, const std::vector<Link>& links, bool hasOptional, Position start) {
        if (links.empty()) {
            return base;
        }
        if (base->kind == NodeKind::Name && links[0].kind == LinkKind::Property && links[0].key->units == u"now") {
            book_.allowDate(static_cast<const NameNode*>(base));
        }
        auto* node = make<AccessNode>(NodeKind::Access, start);
        node->base = base;
        node->links = arena_.list(links);
        node->hasOptional = hasOptional;
        return node;
    }

    void failAtTag() const {
        if (is(Mark::TemplateWhole) || is(Mark::TemplateHead)) {
            fail("tagged templates are not supported");
        }
    }

    void parsePropertyLink(Link& link) {
        const Token name = now();
        if (name.kind != TokenKind::Name && name.kind != TokenKind::Keyword) {
            failAtTag();
            fail("expected the name of a property but found " + shown(name));
        }
        take();
        link.kind = LinkKind::Property;
        link.key = wordOf(name);
        link.at = name.start;
        link.end = previousEnd_;
        refuseProto(link.key, name.start);
    }

    void parseItemLink(Link& link) {
        take();
        link.kind = LinkKind::Item;
        link.item = withIn([&] { return parseExpression(); });
        link.at = link.item->start;
        if (link.item->kind == NodeKind::String) {
            refuseProto(static_cast<const StringNode*>(link.item)->value, link.item->start);
        }
        expect(Mark::RightBracket);
        link.end = previousEnd_;
    }

    void refuseProto(const Text* key, Position at) const {
        if (key->units == u"__proto__") {
            fail("'__proto__' is not supported; use Object.getPrototypeOf and Object.create", at);
        }
    }

    const Text* wordOf(const Token& token) {
        return token.kind == TokenKind::Name ? token.text : tree_.texts.add(toUtf16(spelling(token.mark)));
    }

    Listed<const Expression*> parseArguments() {
        expect(Mark::LeftParen);
        return withIn([&] {
            std::vector<const Expression*> arguments;
            while (!accept(Mark::RightParen)) {
                if (is(Mark::Ellipsis)) {
                    const Position start = take().start;
                    const Expression* list = parseAssignment();
                    auto* spread = make<SpreadNode>(NodeKind::Spread, start);
                    spread->list = list;
                    arguments.push_back(spread);
                } else {
                    arguments.push_back(parseAssignment());
                }
                if (!is(Mark::RightParen)) {
                    if (!is(Mark::Comma)) {
                        fail("expected ',' or ')' but found " + shown(now()));
                    }
                    take();
                }
            }
            return arena_.list(arguments);
        });
    }

    Expression* parseNew() {
        const Level level(*this);
        const Position start = take().start;
        if (is(Mark::Dot)) {
            fail("'new.target' is not supported");
        }
        const Position calleeStart = now().start;
        Expression* callee = is(Mark::KwNew) ? parseNew() : parsePrimary();
        std::vector<Link> links;
        while (is(Mark::Dot) || is(Mark::LeftBracket)) {
            Link link{};
            if (accept(Mark::Dot)) {
                parsePropertyLink(link);
            } else {
                parseItemLink(link);
            }
            links.push_back(link);
        }
        if (is(Mark::QuestionDot)) {
            fail("'?.' cannot be used in the constructor behind 'new'");
        }
        failAtTag();
        callee = makeAccess(callee, links, false, calleeStart);
        auto* node = make<NewNode>(NodeKind::New, start);
        node->callee = callee;
        if (is(Mark::LeftParen)) {
            node->arguments = parseArguments();
        }
        return finish(node, start);
    }

    Expression* parsePrimary() {
        const Token token = now();
        switch (token.kind) {
            case TokenKind::Name:
                failAtAsync();
                take();
                return makeName(token, false);
            case TokenKind::Number: {
                take();
                auto* node = make<NumberNode>(NodeKind::Number, token.start);
                node->value = token.number;
                return node;
            }
            case TokenKind::String: {
                take();
                auto* node = make<StringNode>(NodeKind::String, token.start);
                node->value = token.text;
                return node;
            }
            default: break;
        }
        switch (token.mark) {
            case Mark::KwTrue:
            case Mark::KwFalse: {
                take();
                auto* node = make<BooleanNode>(NodeKind::Boolean, token.start);
                node->value = token.mark == Mark::KwTrue;
                return node;
            }
            case Mark::KwNull: take(); return make<Expression>(NodeKind::Null, token.start);
            case Mark::KwThis: take(); return make<Expression>(NodeKind::This, token.start);
            case Mark::KwFunction: return parseFunctionExpression();
            case Mark::TemplateWhole:
            case Mark::TemplateHead: return parseTemplate();
            case Mark::LeftBracket: return parseArray();
            case Mark::LeftBrace: return parseObject();
            case Mark::LeftParen: {
                take();
                Expression* expression = withIn([&] { return parseExpression(); });
                expect(Mark::RightParen);
                expression->inParentheses = true;
                return expression;
            }
            case Mark::Slash:
            case Mark::SlashAssign: fail("regular expressions are not supported");
            default: unexpected();
        }
    }

    Expression* parseFunctionExpression() {
        const Position start = take().start;
        if (is(Mark::Star)) {
            fail("generators are not supported");
        }
        Function* function = newFunction(FunctionForm::Expression);
        if (!is(Mark::LeftParen)) {
            setWrittenName(function, takeName());
        }
        parseFunctionRest(function, start);
        auto* node = make<FunctionNode>(NodeKind::FunctionValue, start);
        node->function = function;
        return node;
    }

    Expression* parseTemplate() {
        const Position start = now().start;
        std::vector<TemplatePart> parts;
        std::vector<const Expression*> values;
        for (;;) {
            const Token token = now();
            if (token.kind != TokenKind::Template) {
                fail("expected '}' but found " + shown(token));
            }
            take();
            const bool last = token.mark == Mark::TemplateWhole || token.mark == Mark::TemplateTail;
            TemplatePart part{token.text, token.raw, token.start, token.end};
            part.start.column += 1;
            part.end.column -= last ? 1 : 2;
            parts.push_back(part);
            if (last) {
                break;
            }
            values.push_back(withIn([&] { return parseExpression(); }));
        }
        auto* node = make<TemplateNode>(NodeKind::Template, start);
        node->parts = arena_.list(parts);
        node->values = arena_.list(values);
        return node;
    }

    Expression* parseArray() {
        const Position start = take().start;
        const bool outerNoIn = std::exchange(here_.noIn, false);
        std::vector<const Expression*> elements;
        while (!accept(Mark::RightBracket)) {
            if (accept(Mark::Comma)) {
                elements.push_back(nullptr);
                continue;
            }
            SpreadNode* spread = nullptr;
            if (is(Mark::Ellipsis)) {
                const Position spreadStart = take().start;
                const Expression* list = parseElement();
                spread = make<SpreadNode>(NodeKind::Spread, spreadStart);
                spread->list = list;
                elements.push_back(spread);
            } else {
                elements.push_back(parseElement());
            }
            if (!is(Mark::RightBracket)) {
                if (!is(Mark::Comma)) {
                    fail("expected ',' or ']' but found " + shown(now()));
                }
                take();
                if (spread != nullptr) {
                    spread->beforeComma = true;
                }
            }
        }
        here_.noIn = outerNoIn;
        auto* node = make<ArrayNode>(NodeKind::Array, start);
        node->elements = arena_.list(elements);
        return node;
    }

    // The key of a property in front of `:` or of the parameters of a method.
    void parseKey(const Text*& key, const Expression*& computed, const Expression*& keyNode) {
        const Token token = now();
        switch (token.kind) {
            case TokenKind::Name:
            case TokenKind::Keyword: {
                take();
                auto* node = make<NameNode>(NodeKind::Name, token.start);
                node->name = key = wordOf(token);
                keyNode = node;
                return;
            }
            case TokenKind::String:
                key = token.text;
                keyNode = parsePrimary();
                return;
            case TokenKind::Number:
                key = tree_.texts.add(toUtf16(numberToText(token.number)));
                keyNode = parsePrimary();
                return;
            default: break;
        }
        if (!is(Mark::LeftBracket)) {
            fail("expected the name of a property but found " + shown(token));
        }
        take();
        computed = keyNode = withIn([&] { return parseAssignment(); });
        expect(Mark::RightBracket);
    }

    Property parseProperty() {
        Property property{};
        const Token first = now();
        property.start = first.start;
        if (is(Mark::Ellipsis)) {
            take();
            property.form = PropertyForm::Spread;
            property.value = parseElement();
            return property;
        }
        if (is(Mark::Star)) {
            fail("generators are not supported");
        }
        const Mark next = ahead(1).mark;
        const bool standsAlone = next == Mark::Comma || next == Mark::Colon || next == Mark::LeftParen ||
                                 next == Mark::RightBrace || next == Mark::Assign || ahead(1).kind == TokenKind::End;
        if (!standsAlone && (isName(u"get") || isName(u"set"))) {
            fail("getters and setters are not supported");
        }
        if (!standsAlone && isName(u"async")) {
            fail("async functions are not supported");
        }
        parseKey(property.key, property.computed, property.keyNode);
        if (is(Mark::LeftParen)) {
            Function* function = newFunction(FunctionForm::Method);
            function->name = property.key;
            const Position start = now().start;
            parseFunctionRest(function, start);
            auto* node = make<FunctionNode>(NodeKind::FunctionValue, start);
            node->function = function;
            property.form = PropertyForm::Method;
            property.value = node;
        } else if (accept(Mark::Colon)) {
            if (property.key != nullptr) {
                refuseProto(property.key, first.start);
            }
            Expression* value = parseElement();
            if (property.key != nullptr) {
                nameFunction(value, property.key);
            }
            property.value = value;
        } else if (first.kind == TokenKind::Name) {
            property.form = PropertyForm::Shorthand;
            NameNode* name = makeName(first, false);
            property.value = name;
            if (is(Mark::Assign)) {
                if (!cover_.known()) {
                    cover_ = now().start;
                }
                auto* assignment = make<AssignmentNode>(NodeKind::Assignment, first.start);
                assignment->at = take().start;
                assignment->target = toTarget(name);
                Expression* value = parseAssignment();
                nameFunction(value, name->name);
                assignment->value = value;
                property.value = finish(assignment, first.start);
            }
        } else if (first.kind == TokenKind::Keyword) {
            fail("'" + std::string(spelling(first.mark)) + "' is a reserved word and cannot be used as a name",
                 first.start);
        } else {
            fail("expected ':' but found " + shown(now()));
        }
        return property;
    }

    Expression* parseObject() {
        const Position start = take().start;
        const bool outerNoIn = std::exchange(here_.noIn, false);
        std::vector<Property> properties;
        while (!accept(Mark::RightBrace)) {
            Property property = parseProperty();
            property.end = previousEnd_;
            if (!is(Mark::RightBrace)) {
                if (!is(Mark::Comma)) {
                    fail("expected ',' or '}' but found " + shown(now()));
                }
                take();
                property.beforeComma = true;
            }
            properties.push_back(property);
        }
        here_.noIn = outerNoIn;
        auto* node = make<ObjectNode>(NodeKind::Object, start);
        node->properties = arena_.list(properties);
        return node;
    }

    SyntaxTree& tree_;
    Arena& arena_;
    TokenList list_;
    std::vector<bool> beforeArrow_;
    std::size_t at_ = 0;
    Position previousEnd_{1, 1};
    ScopeBook book_;
    std::vector<Function*> functions_;
    Context here_;
    std::vector<Variable*> unready_;  // declared, but the value is still to come
    Position cover_;
    std::uint32_t nesting_ = 0;
    StackGuard stack_;
};

}  // namespace

std::unique_ptr<SyntaxTree> parseProgram(std::shared_ptr<const SourceText> source, std::size_t memory) {
    auto tree = std::make_unique<SyntaxTree>(std::move(source), memory);
    Parser(*tree).run();
    return tree;
}

}  // namespace jsteps
