#include <jsonconverter/value.hpp>

#include "name_index.hpp"

#include <algorithm>

namespace jsonconverter {

namespace {

// Up to here it is faster to compare the names one after the other than to use an index.
constexpr std::size_t members_without_index = 12;

Error no_such_member(std::string_view name) {
    return Error({ErrorCode::no_such_member, "no member \"" + printable(name, 40) + "\""});
}

}  // namespace

Object::Object() noexcept = default;
Object::~Object() = default;

Object::Object(const Object& other) {
    members_.reserve(other.members_.size());
    for (const std::unique_ptr<Member>& member : other.members_) {
        Member& added = add_member(std::string(member->name_));
        added.value_ = member->value_;
    }
}

Object::Object(Object&& other) noexcept
    : members_(std::exchange(other.members_, {})), index_(std::move(other.index_)) {}

Object& Object::operator=(const Object& other) { return *this = Object(other); }

Object& Object::operator=(Object&& other) noexcept {
    // By way of a third object, because `other` may be a part of a member of this one.
    Object taken(std::move(other));
    members_.swap(taken.members_);
    index_.swap(taken.index_);
    return *this;
}

Member* Object::find_member(std::string_view name) const noexcept {
    if (index_ != nullptr) {
        return index_->find(name);
    }
    for (const std::unique_ptr<Member>& member : members_) {
        if (member->name_ == name) {
            return member.get();
        }
    }
    return nullptr;
}

// The caller has made sure that the name is new. If memory runs out, nothing has changed.
Member& Object::add_member(std::string&& name) {
    std::unique_ptr<Member> member(new Member(Member::TakeName{}, std::move(name)));
    std::unique_ptr<detail::NameIndex> new_index;
    const std::size_t count = members_.size() + 1;
    if (index_ != nullptr) {
        index_->reserve(count);
    } else if (count > members_without_index) {
        new_index = std::make_unique<detail::NameIndex>();
        new_index->reserve(count);
        for (const std::unique_ptr<Member>& present : members_) {
            new_index->add(*present);
        }
    }
    if (members_.capacity() == 0) {
        members_.reserve(4);  // most objects have more than one member
    }
    members_.push_back(std::move(member));
    if (new_index != nullptr) {
        index_ = std::move(new_index);
    }
    if (index_ != nullptr) {
        index_->add(*members_.back());
    }
    return *members_.back();
}

const Value* Object::find(TextView name) const noexcept {
    const Member* const member = find_member(name.view());
    return member != nullptr ? &member->value_ : nullptr;
}

Value* Object::find(TextView name) noexcept {
    Member* const member = find_member(name.view());
    return member != nullptr ? &member->value_ : nullptr;
}

const Value& Object::at(TextView name) const {
    const Value* const value = find(name);
    if (value == nullptr) {
        throw no_such_member(name.view());
    }
    return *value;
}

Value& Object::at(TextView name) { return const_cast<Value&>(std::as_const(*this).at(name)); }

Value& Object::operator[](TextView name) {
    Member* const member = find_member(name.view());
    return member != nullptr ? member->value_ : add_member(std::string(name.view())).value_;
}

Value& Object::set(TextView name, Value value) {
    Value& place = (*this)[name];
    place = std::move(value);
    return place;
}

bool Object::erase(TextView name) {
    const Member* const member = find_member(name.view());
    if (member == nullptr) {
        return false;
    }
    if (index_ != nullptr) {
        index_->remove(name.view());
    }
    // The name may be the one inside the member, so it is not used from here on.
    members_.erase(std::find_if(members_.begin(), members_.end(),
                                [member](const std::unique_ptr<Member>& present) { return present.get() == member; }));
    return true;
}

void Object::drop_empty_places() noexcept {
    const auto first_empty = std::remove(members_.begin(), members_.end(), nullptr);
    if (first_empty == members_.end()) {
        return;
    }
    members_.erase(first_empty, members_.end());
    if (index_ != nullptr) {
        // Fewer members than before, so there is room for all of them.
        index_->clear();
        for (const std::unique_ptr<Member>& member : members_) {
            index_->add(*member);
        }
    }
}

void Object::clear() noexcept {
    members_.clear();
    index_.reset();
}

Value object(std::initializer_list<Member> members) {
    Object result;
    result.reserve(members.size());
    for (const Member& member : members) {
        if (result.contains(member.name())) {
            throw Error({ErrorCode::repeated_name, "the name \"" + printable(member.name(), 40) + "\" is given twice"});
        }
        result.set(member.name(), member.value());
    }
    return result;
}

}  // namespace jsonconverter
