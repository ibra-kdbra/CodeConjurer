#pragma once

#include "bytecode/program.h"
#include "runtime/runtime.h"

#include <memory>
#include <vector>

namespace jsteps {

// Executes bytecode. Functions of the script that call each other need no
// native stack; only calls through the library (map, sort, toString ...) do.
class Machine final : public Engine {
public:
    // The program must have passed checkProgram() and must live longer than the
    // machine, like the runtime.
    Machine(Runtime& runtime, const Program& program);
    ~Machine() override;

    // Runs the whole program. Throws ScriptThrow for an exception that the
    // program does not catch.
    void run();

    Value call(Closure& callee, Value self, const Value* arguments, std::uint32_t count, bool constructing) override;
    void capture(Trace& trace) const override;
    void markRoots(Marker& marker) override;

private:
    // An instruction with room for a hint where a property was found last time.
    struct Step {
        Opcode op;
        std::uint16_t hint;
        std::uint32_t a;
        std::uint32_t b;
        std::uint32_t c;
    };
    // From the instruction `start` up to the next entry exceptions go to this
    // guard, or to none.
    struct GuardedPart {
        std::uint32_t start;
        const Guard* guard;
    };
    struct Code {
        const FunctionCode* source;
        std::vector<Step> steps;
        std::vector<GuardedPart> guarded;  // sorted by start
    };
    // One running call. Frames keep their address and are used again.
    struct Frame {
        Frame* below = nullptr;
        Frame* above = nullptr;
        const Code* code = nullptr;
        const Step* at = nullptr;  // current instruction, if it can fail or call
        Value* registers = nullptr;
        Value* carriers = nullptr;
        const FunctionInfo* info = nullptr;
        Closure* closure = nullptr;  // null for the program itself
        Value self;
        Value instance;  // object made by `new`
        const Value* arguments = nullptr;
        std::uint32_t count = 0;
        std::uint32_t result = 0;  // register of the caller
        std::uint32_t level = 0;
        ValueStack::Mark mark{};
    };
    static constexpr std::size_t kFramesPerBlock = 256;

    void load(const FunctionCode& source, Code& code);
    static std::vector<GuardedPart> partsOf(const std::vector<Guard>& guards);
    void push(const FunctionInfo& info, Closure* closure, Value self, const Value* arguments, std::uint32_t count,
              ValueStack::Mark mark);
    void pop();
    Value execute(Frame* first);
    template <bool kWatched>
    Value loop(Frame* first);
    bool unwind(const Frame* first, Thrown* thrown);
    void callList(Frame& frame, const Step& step, bool constructing);
    void watch(const Frame& frame, const Step& step);
    std::u16string textAt(const Frame& frame, Value value) const;
    ScopeCell* scopeIn(Value carrier) const;
    ScopeCell* outerScope(const Frame& frame, std::uint32_t distance) const;
    Iterator* iteratorIn(Value carrier) const;
    ArrayObject* arrayIn(Value value) const;
    [[noreturn]] void misused(const char* what) const;

    Runtime& runtime_;
    const Program& program_;
    std::vector<Value> constants_;     // texts are atoms
    std::vector<FunctionInfo> infos_;  // `code` points to the entry of codes_
    std::vector<Code> codes_;
    std::vector<std::unique_ptr<Frame[]>> blocks_;
    Frame* unused_ = nullptr;  // the frame that the next call gets if the stack is empty
    Frame* top_ = nullptr;
};

}  // namespace jsteps
