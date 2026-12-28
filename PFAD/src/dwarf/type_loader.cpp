#include "dwarf/type_loader.h"

#include <algorithm>

namespace calltrace {

namespace {

bool isDefinedRecord(std::uint16_t tag) {
    return tag == dw::tagClassType || tag == dw::tagStructureType || tag == dw::tagUnionType ||
           tag == dw::tagInterfaceType;
}

std::optional<std::uint64_t> constantOf(const Die& die, std::uint16_t name) {
    const auto value = die.find(name);
    if (!value || !value->isConstant()) return std::nullopt;
    return value->number;
}

std::uint64_t memberOffset(const Die& die, std::vector<std::uint8_t>* expression) {
    const auto location = die.find(dw::atDataMemberLocation);
    if (!location) return 0;
    if (!location->isBlock()) return location->number;
    // DW_OP_plus_uconst alone is another way to write a constant.
    Cursor cursor(location->block);
    if (cursor.size() > 1 && cursor.u8() == dw::opPlusUconst) {
        const std::uint64_t offset = cursor.uleb();
        if (cursor.atEnd()) return offset;
    }
    if (expression) expression->assign(location->block.data, location->block.data + location->block.size);
    return 0;
}

}  // namespace

template <typename Function>
std::function<void(TypeDetails&)> TypeLoader::guarded(Function function) {
    return [this, function](TypeDetails& details) {
        try {
            function(details);
        } catch (const FormatError& problem) {
            information_.warn(std::string("a type cannot be read completely (") + problem.what() + ")");
        }
    };
}

Type& TypeLoader::create() {
    types_.push_back(std::make_unique<Type>());
    return *types_.back();
}

TypePtr TypeLoader::typeOf(const Die& die) {
    const auto attribute = die.findInherited(dw::atType);
    if (!attribute) return nullptr;
    const auto target = attribute->reference();
    if (!target) return &create();
    return load(*target);
}

TypePtr TypeLoader::load(const Die& die) {
    const auto found = known_.find(keyOf(die));
    if (found != known_.end()) return found->second;

    const auto simple = [&](TypeKind kind) -> TypePtr {
        Type& type = create();
        type.kind = kind;
        if (kind == TypeKind::Pointer || kind == TypeKind::Reference || kind == TypeKind::RvalueReference)
            type.size = constantOf(die, dw::atByteSize).value_or(8);
        type.loader = guarded([this, die](TypeDetails& details) { details.target = typeOf(die); });
        return &type;
    };

    TypePtr result = nullptr;
    switch (die.tag()) {
        case dw::tagBaseType: result = loadBase(die); break;
        case dw::tagPointerType: result = simple(TypeKind::Pointer); break;
        case dw::tagReferenceType: result = simple(TypeKind::Reference); break;
        case dw::tagRvalueReferenceType: result = simple(TypeKind::RvalueReference); break;
        case dw::tagConstType: result = simple(TypeKind::Const); break;
        case dw::tagVolatileType: result = simple(TypeKind::Volatile); break;
        case dw::tagRestrictType: result = simple(TypeKind::Restrict); break;
        case dw::tagAtomicType: result = simple(TypeKind::Atomic); break;
        case dw::tagTypedef: {
            Type& type = create();
            type.kind = TypeKind::Alias;
            type.name = names_.completeName(die);
            type.loader = guarded([this, die](TypeDetails& details) { details.target = typeOf(die); });
            result = &type;
            break;
        }
        case dw::tagArrayType: result = loadArray(die); break;
        case dw::tagClassType:
        case dw::tagStructureType:
        case dw::tagInterfaceType:
        case dw::tagUnionType: result = loadRecord(die); break;
        case dw::tagEnumerationType: result = loadEnumeration(die); break;
        case dw::tagSubroutineType: {
            Type& type = create();
            type.kind = TypeKind::Function;
            type.loader = guarded([this, die](TypeDetails& details) {
                details.target = typeOf(die);
                die.unit()->forEachChild(die, [&](const Die& child) {
                    if (child.tag() == dw::tagFormalParameter) details.parameters.push_back(typeOf(child));
                    if (child.tag() == dw::tagUnspecifiedParameters) details.variadic = true;
                    return true;
                });
            });
            result = &type;
            break;
        }
        case dw::tagPtrToMemberType: {
            Type& type = create();
            type.kind = TypeKind::MemberPointer;
            type.loader = guarded([this, die](TypeDetails& details) {
                details.target = typeOf(die);
                const auto container = die.find(dw::atContainingType);
                const auto target = container ? container->reference() : std::nullopt;
                if (target) details.container = load(*target);
                const TypePtr member = plain(details.target);
                if (!member || member->kind != TypeKind::Function) return;
                // The object itself is the first parameter here but not in the source.
                auto& parameters = details.target->details().parameters;
                bool first = true;
                std::vector<TypePtr> written;
                const auto function = die.find(dw::atType)->reference();
                if (!function || function->tag() != dw::tagSubroutineType) return;
                function->unit()->forEachChild(*function, [&](const Die& child) {
                    if (child.tag() != dw::tagFormalParameter) return true;
                    if (!first || !child.flag(dw::atArtificial)) written.push_back(typeOf(child));
                    first = false;
                    return true;
                });
                if (written.size() == parameters.size()) return;
                Type& shown = create();
                shown.kind = TypeKind::Function;
                shown.loaded = details.target->details();
                shown.loaded.parameters = written;
                details.target = &shown;
            });
            result = &type;
            break;
        }
        case dw::tagUnspecifiedType: {
            Type& type = create();
            const std::string_view name = die.name();
            if (name == "void") {
                known_[keyOf(die)] = nullptr;
                return nullptr;
            }
            if (name.find("nullptr") != std::string_view::npos) {
                type.kind = TypeKind::NullPointer;
                type.size = 8;
            } else {
                type.name = std::string(name);
            }
            result = &type;
            break;
        }
        case dw::tagSubrangeType: result = typeOf(die); break;
        default: {
            Type& type = create();
            type.name = names_.ownName(die);
            type.size = constantOf(die, dw::atByteSize);
            result = &type;
            break;
        }
    }
    known_[keyOf(die)] = result;
    return result;
}

TypePtr TypeLoader::loadBase(const Die& die) {
    Type& type = create();
    type.name = names_.ownName(die);
    type.size = constantOf(die, dw::atByteSize);
    switch (constantOf(die, dw::atEncoding).value_or(0)) {
        case dw::encodingBoolean: type.kind = TypeKind::Boolean; break;
        case dw::encodingComplexFloat:
            type.kind = TypeKind::ComplexFloat;
            // GCC calls it "complex double", Clang just "complex".
            if (type.size == 8) type.name = "float complex";
            if (type.size == 16) type.name = "double complex";
            if (type.size == 32) type.name = "long double complex";
            break;
        case dw::encodingFloat: type.kind = TypeKind::Float; break;
        case dw::encodingSigned:
            type.kind = type.name == "wchar_t" ? TypeKind::Character : TypeKind::Integer;
            type.isSigned = true;
            break;
        case dw::encodingUnsigned: type.kind = TypeKind::Integer; break;
        case dw::encodingSignedChar:
            type.kind = TypeKind::Character;
            type.isSigned = true;
            break;
        case dw::encodingUnsignedChar:
        case dw::encodingUtf: type.kind = TypeKind::Character; break;
        default: break;
    }
    return &type;
}

TypePtr TypeLoader::loadEnumeration(const Die& die) {
    if (const auto signature = die.find(dw::atSignature))
        if (const auto target = signature->reference(); target && !(*target == die)) return load(*target);
    Type& type = create();
    known_[keyOf(die)] = &type;
    type.kind = TypeKind::Enumeration;
    if (!die.name().empty()) type.name = names_.completeName(die);
    if (die.unit()->isC()) type.keyword = "enum";
    type.scope = names_.prefix(die);
    type.isScoped = die.flag(dw::atEnumClass);
    type.size = constantOf(die, dw::atByteSize);
    const TypePtr underlying = plain(die.find(dw::atType) ? typeOf(die) : nullptr);
    if (underlying) {
        type.isSigned = underlying->isSigned;
        if (!type.size) type.size = underlying->size;
    } else {
        // Without a stated type only a negative number shows that the type has a sign.
        die.unit()->forEachChild(die, [&](const Die& child) {
            const auto value = child.find(dw::atConstValue);
            if (value && (value->form == dw::formSdata || value->form == dw::formImplicitConst) &&
                static_cast<std::int64_t>(value->number) < 0)
                type.isSigned = true;
            return !type.isSigned;
        });
    }
    type.loader = guarded([die](TypeDetails& details) {
        die.unit()->forEachChild(die, [&](const Die& child) {
            if (child.tag() == dw::tagEnumerator)
                details.enumerators.push_back(
                    {std::string(child.name()), constantOf(child, dw::atConstValue).value_or(0)});
            return true;
        });
    });
    return &type;
}

TypePtr TypeLoader::loadArray(const Die& die) {
    std::vector<std::optional<std::uint64_t>> counts;
    die.unit()->forEachChild(die, [&](const Die& child) {
        if (child.tag() == dw::tagSubrangeType) {
            auto count = constantOf(child, dw::atCount);
            if (!count)
                if (const auto last = constantOf(child, dw::atUpperBound)) count = *last + 1;
            counts.push_back(count);
        }
        return counts.size() < 32;
    });
    if (counts.empty()) counts.emplace_back();

    Type& outermost = create();
    known_[keyOf(die)] = &outermost;
    outermost.kind = TypeKind::Array;
    outermost.isVector = die.flag(dw::atGnuVector);
    outermost.size = constantOf(die, dw::atByteSize);
    if (!die.name().empty()) outermost.name = names_.ownName(die);
    Type* current = &outermost;
    for (std::size_t i = 0; i + 1 < counts.size(); ++i) {
        Type& inner = create();
        inner.kind = TypeKind::Array;
        current->loaded.count = counts[i];
        current->loaded.target = &inner;
        current = &inner;
    }
    current->loader = guarded([this, die, count = counts.back()](TypeDetails& details) {
        details.count = count;
        details.target = typeOf(die);
    });
    return &outermost;
}

TypePtr TypeLoader::loadRecord(const Die& die) {
    if (const auto signature = die.find(dw::atSignature))
        if (const auto target = signature->reference(); target && !(*target == die)) return load(*target);

    const bool lambda = NameBuilder::isLambda(die);
    const bool named = lambda || (!die.name().empty() && die.name().substr(0, 8) != "<unnamed");
    const std::string name = named ? names_.completeName(die) : std::string();
    if (die.flag(dw::atDeclaration) && named)
        if (const auto definition = findDefinition(die, name)) return load(*definition);

    Type& type = create();
    known_[keyOf(die)] = &type;
    type.kind = die.tag() == dw::tagUnionType ? TypeKind::Union : TypeKind::Structure;
    type.name = name;
    if (die.unit()->isC()) type.keyword = type.kind == TypeKind::Union ? "union" : "struct";
    type.size = constantOf(die, dw::atByteSize);
    type.alignment = constantOf(die, dw::atAlignment);
    type.isIncomplete = die.flag(dw::atDeclaration);
    type.loader = guarded([this, die](TypeDetails& details) { loadMembers(die, details); });
    switch (constantOf(die, dw::atCallingConvention).value_or(0)) {
        case dw::conventionPassByReference: type.passing = Passing::ByReference; break;
        case dw::conventionPassByValue: type.passing = Passing::ByValue; break;
        default:
            if (die.unit()->isC()) {
                type.passing = Passing::ByValue;
            } else if (!type.isIncomplete) {
                type.passing = passingFromMembers(die, type);
            }
    }
    return &type;
}

// Compilers can leave out how objects of a class are passed. The rule of the C++ ABI: by address if copying, moving or
// destroying the object needs a function call.
Passing TypeLoader::passingFromMembers(const Die& die, const Type& type) {
    std::string_view simpleName = die.name();
    simpleName = simpleName.substr(0, simpleName.find('<'));
    bool byAddress = false;
    die.unit()->forEachChild(die, [&](const Die& child) {
        if (child.tag() == dw::tagInheritance) {
            byAddress = byAddress || constantOf(child, dw::atVirtuality).value_or(0) != 0;
        } else if (child.tag() == dw::tagSubprogram) {
            if (constantOf(child, dw::atVirtuality).value_or(0) != 0) byAddress = true;
            const std::string_view name = child.name();
            const bool destructor = !name.empty() && name.front() == '~';
            if (!destructor && name != simpleName) return true;
            if (child.flag(dw::atArtificial) || constantOf(child, dw::atDefaulted).value_or(0) == 1) return true;
            if (destructor) {
                byAddress = true;
                return false;
            }
            // A constructor for copying or moving has one parameter besides the object: a reference to the same class.
            int parameters = 0;
            bool sameClass = false;
            child.unit()->forEachChild(child, [&](const Die& parameter) {
                if (parameter.tag() != dw::tagFormalParameter || parameter.flag(dw::atArtificial)) return true;
                const TypePtr given = plain(typeOf(parameter));
                sameClass = given && isReference(*given) && plain(given->details().target) == &type;
                ++parameters;
                return true;
            });
            if (parameters == 1 && sameClass) byAddress = true;
        }
        return !byAddress;
    });
    if (byAddress) return Passing::ByReference;
    for (const Member& member : type.details().members) {
        if (!member.virtualBase.empty()) return Passing::ByReference;
        TypePtr inner = plain(member.type);
        for (int i = 0; inner && inner->kind == TypeKind::Array && i < 8; ++i) inner = plain(inner->details().target);
        if (inner && isRecord(*inner) && inner->passing == Passing::ByReference) return Passing::ByReference;
    }
    return Passing::ByValue;
}

void TypeLoader::loadMembers(const Die& die, TypeDetails& details) {
    die.unit()->forEachChild(die, [&](const Die& child) {
        switch (child.tag()) {
            case dw::tagMember:
            case dw::tagInheritance: loadMember(child, details); break;
            case dw::tagTemplateTypeParameter: details.templateArguments.push_back(typeOf(child)); break;
            default: break;
        }
        return true;
    });
    if (!NameBuilder::isLambda(die)) return;
    // GCC writes "__count" for the captured variable `count`.
    for (Member& member : details.members)
        if (member.name.size() > 2 && member.name.compare(0, 2, "__") == 0) member.name.erase(0, 2);
}

void TypeLoader::loadMember(const Die& die, TypeDetails& details) {
    // Static members, and what the compiler added (the pointer to the virtual functions).
    if (die.flag(dw::atDeclaration) || die.flag(dw::atExternal) || die.flag(dw::atArtificial)) return;
    Member member;
    member.isBase = die.tag() == dw::tagInheritance;
    member.type = typeOf(die);
    member.offset = memberOffset(die, member.isBase ? &member.virtualBase : nullptr);
    if (member.isBase) {
        const TypePtr base = plain(member.type);
        // An empty base class says nothing.
        if (!base || (isRecord(*base) && base->details().members.empty() && !base->isIncomplete)) return;
        member.name = base->name;
    } else {
        member.name = std::string(die.name());
        if (member.name.substr(0, 5) == "_vptr") return;
    }
    if (const auto bits = constantOf(die, dw::atBitSize); bits && *bits > 0 && *bits <= 128) {
        member.bitSize = static_cast<std::uint32_t>(*bits);
        if (const auto position = constantOf(die, dw::atDataBitOffset)) {
            member.bitOffset = *position;
        } else {
            // The old way counts from the highest bit of a storage unit.
            const std::uint64_t unit =
                constantOf(die, dw::atByteSize).value_or(sizeOf(member.type).value_or(4)) * 8;
            const std::uint64_t fromTop = constantOf(die, dw::atBitOffset).value_or(0);
            member.bitOffset = member.offset * 8 + unit - fromTop - *bits;
        }
        member.offset = member.bitOffset / 8;
    }
    details.members.push_back(std::move(member));
}

std::optional<Die> TypeLoader::findDefinition(const Die& declaration, const std::string& name) {
    if (!definitions_) {
        definitions_.emplace();
        for (const Unit* unit : information_.codeUnits()) {
            try {
                std::uint64_t position = unit->firstDie;
                while (position < unit->end) {
                    information_.charge(1);
                    const auto die = unit->dieAt(position);
                    if (!die) {
                        ++position;
                        continue;
                    }
                    if (isDefinedRecord(die->tag()) && !die->flag(dw::atDeclaration) && !die->name().empty())
                        definitions_->emplace(std::string(die->name().substr(0, 4096)), *die);
                    position = die->endOfAttributes();
                }
            } catch (const FormatError&) {
                // Already reported when the functions of the unit were collected.
            }
        }
    }
    const auto [from, to] = definitions_->equal_range(std::string(declaration.name().substr(0, 4096)));
    for (auto entry = from; entry != to; ++entry)
        if (names_.completeName(entry->second) == name) return entry->second;
    return std::nullopt;
}

}  // namespace calltrace
