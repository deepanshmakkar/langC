#include "langc/sema/generics.h"

#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

namespace langc::sema {
namespace {

using Substitutions = std::map<std::string, Type>;

Type substitute(const Type& type, const Substitutions& substitutions) {
    if (type.kind == Type::Kind::Parameter) {
        const auto found = substitutions.find(type.name);
        if (found != substitutions.end()) {
            return found->second;
        }
        return type;
    }
    Type result = type;
    for (Type& argument : result.arguments) {
        argument = substitute(argument, substitutions);
    }
    return result;
}

bool unify(const Type& left, const Type& right) {
    if (left.kind == Type::Kind::Parameter || right.kind == Type::Kind::Parameter) {
        return true;
    }
    if (left.kind != right.kind) {
        return false;
    }
    switch (left.kind) {
    case Type::Kind::Primitive:
        return left.primitive == right.primitive;
    case Type::Kind::Nominal:
        if (left.name != right.name || left.arguments.size() != right.arguments.size()) {
            return false;
        }
        for (std::size_t i = 0; i < left.arguments.size(); ++i) {
            if (!unify(left.arguments[i], right.arguments[i])) {
                return false;
            }
        }
        return true;
    case Type::Kind::Reference:
        return !left.arguments.empty() && !right.arguments.empty() &&
               left.mutable_reference == right.mutable_reference &&
               unify(left.arguments.front(), right.arguments.front());
    case Type::Kind::Array:
        return !left.arguments.empty() && !right.arguments.empty() &&
               left.array_length == right.array_length &&
               unify(left.arguments.front(), right.arguments.front());
    case Type::Kind::Parameter:
        return true;
    case Type::Kind::Closure:
        return left.callable == right.callable &&
               left.closure_has_captures == right.closure_has_captures &&
               left.closure_needs_drop == right.closure_needs_drop;
    }
    return false;
}

bool matchType(const Type& pattern, const Type& actual, Substitutions& bindings) {
    if (pattern.kind == Type::Kind::Parameter) {
        if (pattern.name == "Self") {
            return actual == Type::parameter("Self");
        }
        const auto found = bindings.find(pattern.name);
        if (found != bindings.end()) {
            return found->second == actual;
        }
        bindings.emplace(pattern.name, actual);
        return true;
    }
    if (pattern.kind != actual.kind) {
        return false;
    }
    switch (pattern.kind) {
    case Type::Kind::Primitive:
        return pattern.primitive == actual.primitive;
    case Type::Kind::Nominal:
        if (pattern.name != actual.name || pattern.arguments.size() != actual.arguments.size()) {
            return false;
        }
        for (std::size_t i = 0; i < pattern.arguments.size(); ++i) {
            if (!matchType(pattern.arguments[i], actual.arguments[i], bindings)) {
                return false;
            }
        }
        return true;
    case Type::Kind::Reference:
        return !pattern.arguments.empty() && !actual.arguments.empty() &&
               pattern.mutable_reference == actual.mutable_reference &&
               matchType(pattern.arguments.front(), actual.arguments.front(), bindings);
    case Type::Kind::Array:
        return !pattern.arguments.empty() && !actual.arguments.empty() &&
               pattern.array_length == actual.array_length &&
               matchType(pattern.arguments.front(), actual.arguments.front(), bindings);
    case Type::Kind::Closure:
        return pattern.callable == actual.callable &&
               pattern.closure_has_captures == actual.closure_has_captures &&
               pattern.closure_needs_drop == actual.closure_needs_drop;
    case Type::Kind::Parameter:
        return true;
    }
    return false;
}

const NominalType* findType(const Program& program, const std::string& name) {
    const auto found = std::find_if(program.types.begin(), program.types.end(),
                                    [&](const NominalType& type) { return type.name == name; });
    return found == program.types.end() ? nullptr : &*found;
}

const TraitDecl* findTrait(const Program& program, const std::string& name) {
    const auto found = std::find_if(program.traits.begin(), program.traits.end(),
                                    [&](const TraitDecl& trait) { return trait.name == name; });
    return found == program.traits.end() ? nullptr : &*found;
}

const GenericFunction* findFunction(const Program& program, const std::string& name) {
    const auto found =
        std::find_if(program.functions.begin(), program.functions.end(),
                     [&](const GenericFunction& function) { return function.name == name; });
    return found == program.functions.end() ? nullptr : &*found;
}

bool validType(const Program& program, const Type& type, const std::set<std::string>& parameters,
               std::vector<GenericDiagnostic>& diagnostics, const std::string& context,
               bool allow_self = false) {
    switch (type.kind) {
    case Type::Kind::Primitive:
        return true;
    case Type::Kind::Parameter:
        if (allow_self && type.name == "Self") {
            return true;
        }
        if (!parameters.contains(type.name)) {
            diagnostics.push_back(
                {"E0302", "unknown generic parameter `" + type.name + "`", context});
            return false;
        }
        return true;
    case Type::Kind::Reference:
        if (type.arguments.empty()) {
            diagnostics.push_back({"E0302", "reference type is missing its referent", context});
            return false;
        }
        return validType(program, type.arguments.front(), parameters, diagnostics, context,
                         allow_self);
    case Type::Kind::Closure:
        return true;
    case Type::Kind::Array:
        if (type.arguments.empty()) {
            diagnostics.push_back({"E0302", "array type is missing its element", context});
            return false;
        }
        if (type.array_length == 0) {
            diagnostics.push_back({"E0302", "array length must be positive", context});
            return false;
        }
        return validType(program, type.arguments.front(), parameters, diagnostics, context,
                         allow_self);
    case Type::Kind::Nominal: {
        const NominalType* declaration = findType(program, type.name);
        if (declaration == nullptr) {
            diagnostics.push_back({"E0304", "unknown nominal type `" + type.name + "`", context});
            return false;
        }
        if (type.arguments.size() != declaration->type_parameters.size()) {
            diagnostics.push_back(
                {"E0302", "wrong number of type arguments for `" + type.name + "`", context});
            return false;
        }
        bool valid = true;
        for (const Type& argument : type.arguments) {
            valid =
                validType(program, argument, parameters, diagnostics, context, allow_self) && valid;
        }
        return valid;
    }
    }
    return false;
}

MethodSignature freshenMethod(MethodSignature method, std::size_t& counter) {
    Substitutions renamed;
    std::vector<std::string> names;
    names.reserve(method.type_parameters.size());
    for (const std::string& parameter : method.type_parameters) {
        const std::string fresh = "$m" + std::to_string(counter++);
        renamed[parameter] = Type::parameter(fresh);
        names.push_back(fresh);
    }
    method.type_parameters = std::move(names);
    for (Type& parameter : method.parameters) {
        parameter = substitute(parameter, renamed);
    }
    method.result = substitute(method.result, renamed);
    return method;
}

bool validSignature(const Program& program, const MethodSignature& method,
                    const std::set<std::string>& outer_parameters,
                    std::vector<GenericDiagnostic>& diagnostics, const std::string& context) {
    if (std::set<std::string>(method.type_parameters.begin(), method.type_parameters.end())
            .size() != method.type_parameters.size()) {
        diagnostics.push_back(
            {"E0202", "duplicate type parameter in method `" + method.name + "`", context});
    }
    std::set<std::string> parameters = outer_parameters;
    parameters.insert(method.type_parameters.begin(), method.type_parameters.end());
    bool valid = true;
    for (const Type& parameter : method.parameters) {
        valid = validType(program, parameter, parameters, diagnostics, context, true) && valid;
    }
    valid = validType(program, method.result, parameters, diagnostics, context, true) && valid;
    return valid;
}

std::vector<std::set<std::string>> normalizedBounds(const MethodSignature& method) {
    std::vector<std::set<std::string>> result(method.type_parameters.size());
    for (std::size_t i = 0; i < method.parameter_bounds.size() && i < result.size(); ++i) {
        result[i].insert(method.parameter_bounds[i].begin(), method.parameter_bounds[i].end());
    }
    return result;
}

bool sameSignature(const MethodSignature& left, const MethodSignature& right) {
    if (left.name != right.name || left.receiver != right.receiver ||
        left.unsafe_fn != right.unsafe_fn ||
        left.type_parameters.size() != right.type_parameters.size() ||
        normalizedBounds(left) != normalizedBounds(right) ||
        left.parameters.size() != right.parameters.size()) {
        return false;
    }
    Substitutions renamed;
    for (std::size_t i = 0; i < left.type_parameters.size(); ++i) {
        renamed[right.type_parameters[i]] = Type::parameter(left.type_parameters[i]);
    }
    for (std::size_t i = 0; i < left.parameters.size(); ++i) {
        if (left.parameters[i] != substitute(right.parameters[i], renamed)) {
            return false;
        }
    }
    return left.result == substitute(right.result, renamed);
}

bool validBounds(const Program& program, const std::vector<std::vector<std::string>>& bounds,
                 std::size_t parameter_count, std::vector<GenericDiagnostic>& diagnostics,
                 const std::string& context) {
    if (bounds.size() > parameter_count) {
        diagnostics.push_back({"E0304", "bounds given for a missing type parameter", context});
        return false;
    }
    bool valid = true;
    for (const auto& parameter_bounds : bounds) {
        for (const std::string& bound : parameter_bounds) {
            if (findTrait(program, bound) == nullptr) {
                diagnostics.push_back({"E0304", "unknown trait bound `" + bound + "`", context});
                valid = false;
            }
        }
    }
    return valid;
}

bool dropImplShape(const Program& program, const TraitDecl& trait, const TraitImpl& impl) {
    const NominalType* self = impl.self_type.kind == Type::Kind::Nominal
                                  ? findType(program, impl.self_type.name)
                                  : nullptr;
    return trait.builtin && impl.trait_arguments.empty() && self != nullptr &&
           self->package_local && impl.methods.size() == 1 && impl.methods.front().name == "drop" &&
           impl.methods.front().receiver == ReceiverKind::Mutable &&
           impl.methods.front().parameters.empty() &&
           impl.methods.front().type_parameters.empty() && !impl.methods.front().unsafe_fn &&
           impl.methods.front().result == Type::scalar(Primitive::Unit);
}

bool boundsSatisfied(const GenericChecker& checker, const std::vector<std::string>& type_parameters,
                     const std::vector<std::vector<std::string>>& parameter_bounds,
                     const Substitutions& bindings) {
    for (std::size_t i = 0; i < parameter_bounds.size() && i < type_parameters.size(); ++i) {
        const auto found = bindings.find(type_parameters[i]);
        if (found == bindings.end() || found->second.kind == Type::Kind::Parameter) {
            continue;
        }
        for (const std::string& bound : parameter_bounds[i]) {
            if (!checker.implementsTrait(found->second, bound)) {
                return false;
            }
        }
    }
    return true;
}

bool allParametersBound(const std::vector<std::string>& parameters, const Substitutions& bindings) {
    for (const std::string& parameter : parameters) {
        const auto found = bindings.find(parameter);
        if (found == bindings.end() || found->second.kind == Type::Kind::Parameter) {
            return false;
        }
    }
    return true;
}

bool traitParameterBoundsSatisfied(const GenericChecker& checker, const TraitDecl& trait,
                                   const std::vector<Type>& arguments,
                                   const Substitutions& bindings) {
    for (std::size_t i = 0; i < trait.type_parameters.size() && i < arguments.size(); ++i) {
        const Type argument = substitute(arguments[i], bindings);
        if (argument.kind == Type::Kind::Parameter) {
            continue;
        }
        if (i >= trait.parameter_bounds.size()) {
            continue;
        }
        for (const std::string& bound : trait.parameter_bounds[i]) {
            if (!checker.implementsTrait(argument, bound)) {
                return false;
            }
        }
    }
    return true;
}

bool boundProvable(const Program& program, const GenericChecker& checker, const Type& argument,
                   const std::string& bound, const TraitImpl& enclosing) {
    for (const TraitImpl& candidate : program.trait_impls) {
        if (candidate.trait_name != bound) {
            continue;
        }
        Substitutions map;
        map["Self"] = argument;
        if (!matchType(candidate.self_type, argument, map)) {
            continue;
        }
        bool satisfied = true;
        for (std::size_t i = 0;
             i < candidate.type_parameters.size() && i < candidate.parameter_bounds.size(); ++i) {
            const auto found = map.find(candidate.type_parameters[i]);
            const Type mapped =
                found == map.end() ? Type::parameter(candidate.type_parameters[i]) : found->second;
            for (const std::string& required : candidate.parameter_bounds[i]) {
                if (mapped.kind == Type::Kind::Parameter) {
                    const auto parameter = std::find(enclosing.type_parameters.begin(),
                                                     enclosing.type_parameters.end(), mapped.name);
                    if (parameter == enclosing.type_parameters.end()) {
                        satisfied = false;
                        break;
                    }
                    const std::size_t index = static_cast<std::size_t>(
                        std::distance(enclosing.type_parameters.begin(), parameter));
                    if (index >= enclosing.parameter_bounds.size() ||
                        std::find(enclosing.parameter_bounds[index].begin(),
                                  enclosing.parameter_bounds[index].end(),
                                  required) == enclosing.parameter_bounds[index].end()) {
                        satisfied = false;
                        break;
                    }
                } else if (!checker.implementsTrait(mapped, required)) {
                    satisfied = false;
                    break;
                }
            }
            if (!satisfied) {
                break;
            }
        }
        if (satisfied) {
            return true;
        }
    }
    return false;
}

bool typeValid(const Program& program, const Type& type,
               const std::set<std::string>& parameters = {}) {
    std::vector<GenericDiagnostic> diagnostics;
    return validType(program, type, parameters, diagnostics, "type", true);
}

std::string instanceKey(const std::string& name, const std::vector<Type>& arguments) {
    std::ostringstream out;
    out << name;
    for (const Type& argument : arguments) {
        out << '|' << typeName(argument);
        if (argument.kind == Type::Kind::Closure) {
            out << ':' << (argument.closure_has_captures ? 'c' : '-')
                << (argument.closure_needs_drop ? 'd' : '-');
        }
    }
    return out.str();
}

} // namespace

Type Type::scalar(Primitive value) {
    Type type;
    type.kind = Kind::Primitive;
    type.primitive = value;
    return type;
}

Type Type::nominal(std::string name, std::vector<Type> arguments) {
    Type type;
    type.kind = Kind::Nominal;
    type.name = std::move(name);
    type.arguments = std::move(arguments);
    return type;
}

Type Type::parameter(std::string name) {
    Type type;
    type.kind = Kind::Parameter;
    type.name = std::move(name);
    return type;
}

Type Type::reference(Type pointee, bool mutable_reference) {
    Type type;
    type.kind = Kind::Reference;
    type.mutable_reference = mutable_reference;
    type.arguments.push_back(std::move(pointee));
    return type;
}

Type Type::closure(CallableCapability capability, bool has_captures, bool needs_drop) {
    Type type;
    type.kind = Kind::Closure;
    type.callable = capability;
    type.closure_has_captures = has_captures;
    type.closure_needs_drop = needs_drop;
    return type;
}

Type Type::array(Type element, std::uint64_t length) {
    Type type;
    type.kind = Kind::Array;
    type.array_length = length;
    type.arguments.push_back(std::move(element));
    return type;
}

bool operator==(const Type& left, const Type& right) noexcept {
    return left.kind == right.kind && left.primitive == right.primitive &&
           left.name == right.name && left.arguments == right.arguments &&
           left.mutable_reference == right.mutable_reference &&
           left.array_length == right.array_length && left.callable == right.callable &&
           left.closure_has_captures == right.closure_has_captures &&
           left.closure_needs_drop == right.closure_needs_drop;
}

std::string typeName(const Type& type) {
    switch (type.kind) {
    case Type::Kind::Primitive:
        switch (type.primitive) {
        case Primitive::I32:
            return "i32";
        case Primitive::Bool:
            return "bool";
        case Primitive::Unit:
            return "unit";
        }
        return "unit";
    case Type::Kind::Nominal: {
        std::string result = type.name;
        if (!type.arguments.empty()) {
            result += "<";
            for (std::size_t i = 0; i < type.arguments.size(); ++i) {
                if (i != 0) {
                    result += ", ";
                }
                result += typeName(type.arguments[i]);
            }
            result += ">";
        }
        return result;
    }
    case Type::Kind::Parameter:
        return type.name;
    case Type::Kind::Reference:
        return type.arguments.empty()
                   ? "<invalid reference>"
                   : (type.mutable_reference ? "&mut " : "&") + typeName(type.arguments.front());
    case Type::Kind::Array:
        return type.arguments.empty() ? "<invalid array>"
                                      : "[" + typeName(type.arguments.front()) + "; " +
                                            std::to_string(type.array_length) + "]";
    case Type::Kind::Closure:
        switch (type.callable) {
        case CallableCapability::Fn:
            return "Fn";
        case CallableCapability::FnMut:
            return "FnMut";
        case CallableCapability::FnOnce:
            return "FnOnce";
        case CallableCapability::None:
            return "closure";
        }
    }
    return "?";
}

std::vector<GenericDiagnostic> GenericChecker::check() const {
    std::vector<GenericDiagnostic> diagnostics;
    std::set<std::string> type_names;
    for (const NominalType& type : program_.types) {
        if (!type_names.insert(type.name).second) {
            diagnostics.push_back(
                {"E0202", "duplicate nominal type `" + type.name + "`", "package"});
        }
        if (!type.enum_type && !type.variants.empty()) {
            diagnostics.push_back(
                {"E0302", "struct `" + type.name + "` cannot declare enum variants", type.name});
        }
        if (type.enum_type && !type.fields.empty()) {
            diagnostics.push_back(
                {"E0302", "enum `" + type.name + "` cannot declare fields", type.name});
        }
        std::set<std::string> parameters(type.type_parameters.begin(), type.type_parameters.end());
        if (parameters.size() != type.type_parameters.size()) {
            diagnostics.push_back(
                {"E0202", "duplicate type parameter on `" + type.name + "`", type.name});
        }
        for (const Field& field : type.fields) {
            validType(program_, field.type, parameters, diagnostics, type.name);
        }
        for (const Type& variant : type.variants) {
            validType(program_, variant, parameters, diagnostics, type.name);
        }
    }

    std::set<std::string> trait_names;
    for (const TraitDecl& trait : program_.traits) {
        if (!trait_names.insert(trait.name).second) {
            diagnostics.push_back({"E0202", "duplicate trait `" + trait.name + "`", "package"});
        }
        std::set<std::string> trait_parameters(trait.type_parameters.begin(),
                                               trait.type_parameters.end());
        if (trait_parameters.size() != trait.type_parameters.size()) {
            diagnostics.push_back(
                {"E0202", "duplicate type parameter on trait `" + trait.name + "`", trait.name});
        }
        validBounds(program_, trait.parameter_bounds, trait.type_parameters.size(), diagnostics,
                    trait.name);
        std::set<std::string> methods;
        for (const MethodSignature& method : trait.methods) {
            if (!methods.insert(method.name).second) {
                diagnostics.push_back(
                    {"E0304", "duplicate trait method `" + method.name + "`", trait.name});
            }
            if (method.receiver == ReceiverKind::None && !trait.builtin) {
                diagnostics.push_back({"E0304",
                                       "trait method `" + method.name + "` requires a receiver",
                                       trait.name});
            }
            validBounds(program_, method.parameter_bounds, method.type_parameters.size(),
                        diagnostics, trait.name);
            validSignature(program_, method, trait_parameters, diagnostics, trait.name);
        }
    }

    std::set<std::string> function_names;
    for (const GenericFunction& function : program_.functions) {
        if (!function_names.insert(function.name).second) {
            diagnostics.push_back(
                {"E0202", "duplicate function `" + function.name + "`", "package"});
        }
        std::set<std::string> parameters(function.type_parameters.begin(),
                                         function.type_parameters.end());
        if (parameters.size() != function.type_parameters.size()) {
            diagnostics.push_back(
                {"E0202", "duplicate type parameter on `" + function.name + "`", function.name});
        }
        validBounds(program_, function.parameter_bounds, function.type_parameters.size(),
                    diagnostics, function.name);
        for (const Type& parameter : function.parameters) {
            validType(program_, parameter, parameters, diagnostics, function.name);
        }
        validType(program_, function.result, parameters, diagnostics, function.name);
        for (const Call& call : function.calls) {
            for (const Type& argument : call.arguments) {
                validType(program_, argument, parameters, diagnostics, function.name);
            }
        }
    }

    for (const InherentImpl& impl : program_.inherent_impls) {
        std::set<std::string> parameters(impl.type_parameters.begin(), impl.type_parameters.end());
        validBounds(program_, impl.parameter_bounds, impl.type_parameters.size(), diagnostics,
                    typeName(impl.self_type));
        validType(program_, impl.self_type, parameters, diagnostics, typeName(impl.self_type));
        std::set<std::string> methods;
        for (const MethodSignature& method : impl.methods) {
            if (!methods.insert(method.name).second) {
                diagnostics.push_back({"E0304", "duplicate inherent method `" + method.name + "`",
                                       typeName(impl.self_type)});
            }
            validBounds(program_, method.parameter_bounds, method.type_parameters.size(),
                        diagnostics, typeName(impl.self_type));
            validSignature(program_, method, parameters, diagnostics, typeName(impl.self_type));
        }
    }

    std::set<std::string> drop_types;
    for (std::size_t i = 0; i < program_.trait_impls.size(); ++i) {
        const TraitImpl& impl = program_.trait_impls[i];
        const TraitDecl* trait = findTrait(program_, impl.trait_name);
        if (trait == nullptr) {
            diagnostics.push_back(
                {"E0304", "unknown trait `" + impl.trait_name + "`", typeName(impl.self_type)});
            continue;
        }
        const bool is_drop = impl.trait_name == "Drop";
        if (is_drop) {
            if (!dropImplShape(program_, *trait, impl)) {
                diagnostics.push_back(
                    {"E0304",
                     "Drop must be implemented for a local nominal type with `fn drop(&mut self)`",
                     typeName(impl.self_type)});
            } else if (!drop_types.insert(typeName(impl.self_type)).second) {
                diagnostics.push_back(
                    {"E0304", "duplicate Drop implementation", typeName(impl.self_type)});
            }
        } else if (trait->builtin || impl.trait_name == "Copy") {
            diagnostics.push_back(
                {"E0304",
                 "user implementations of reserved trait `" + impl.trait_name + "` are forbidden",
                 typeName(impl.self_type)});
        }
        if (impl.trait_arguments.size() != trait->type_parameters.size()) {
            diagnostics.push_back(
                {"E0304", "wrong number of type arguments for trait `" + impl.trait_name + "`",
                 typeName(impl.self_type)});
        }
        for (const Type& argument : impl.trait_arguments) {
            validType(
                program_, argument,
                std::set<std::string>(impl.type_parameters.begin(), impl.type_parameters.end()),
                diagnostics, typeName(impl.self_type));
        }
        if (trait->type_parameters.size() == impl.trait_arguments.size()) {
            for (std::size_t arg_index = 0; arg_index < impl.trait_arguments.size(); ++arg_index) {
                const Type& argument = impl.trait_arguments[arg_index];
                if (arg_index >= trait->parameter_bounds.size()) {
                    continue;
                }
                for (const std::string& bound : trait->parameter_bounds[arg_index]) {
                    if (argument.kind == Type::Kind::Parameter) {
                        const auto parameter = std::find(impl.type_parameters.begin(),
                                                         impl.type_parameters.end(), argument.name);
                        if (parameter == impl.type_parameters.end()) {
                            diagnostics.push_back(
                                {"E0304",
                                 "trait argument `" + argument.name + "` is not an impl parameter",
                                 "impl"});
                            continue;
                        }
                        const std::size_t index = static_cast<std::size_t>(
                            std::distance(impl.type_parameters.begin(), parameter));
                        const bool declared =
                            index < impl.parameter_bounds.size() &&
                            std::find(impl.parameter_bounds[index].begin(),
                                      impl.parameter_bounds[index].end(),
                                      bound) != impl.parameter_bounds[index].end();
                        if (!declared) {
                            diagnostics.push_back({"E0304",
                                                   "impl parameter `" + argument.name +
                                                       "` does not satisfy `" + bound + "`",
                                                   "impl"});
                        }
                    } else {
                        std::function<bool(const Type&)> structurally_copy = [&](const Type& type) {
                            if (isCopy(type)) {
                                return true;
                            }
                            if (type.kind == Type::Kind::Parameter) {
                                const auto parameter =
                                    std::find(impl.type_parameters.begin(),
                                              impl.type_parameters.end(), type.name);
                                if (parameter == impl.type_parameters.end()) {
                                    return false;
                                }
                                const std::size_t index = static_cast<std::size_t>(
                                    std::distance(impl.type_parameters.begin(), parameter));
                                return index < impl.parameter_bounds.size() &&
                                       std::find(impl.parameter_bounds[index].begin(),
                                                 impl.parameter_bounds[index].end(),
                                                 "Copy") != impl.parameter_bounds[index].end();
                            }
                            if (type.kind == Type::Kind::Array && !type.arguments.empty()) {
                                return structurally_copy(type.arguments.front());
                            }
                            if (type.kind != Type::Kind::Nominal) {
                                return false;
                            }
                            const NominalType* declaration = findType(program_, type.name);
                            if (declaration == nullptr || declaration->user_drop ||
                                type.name == "Vec" || type.name == "String") {
                                return false;
                            }
                            Substitutions substitutions;
                            for (std::size_t argument_index = 0;
                                 argument_index < declaration->type_parameters.size() &&
                                 argument_index < type.arguments.size();
                                 ++argument_index) {
                                substitutions[declaration->type_parameters[argument_index]] =
                                    type.arguments[argument_index];
                            }
                            if (declaration->enum_type) {
                                return std::all_of(declaration->variants.begin(),
                                                   declaration->variants.end(),
                                                   [&](const Type& payload) {
                                                       return structurally_copy(
                                                           substitute(payload, substitutions));
                                                   });
                            }
                            return std::all_of(declaration->fields.begin(),
                                               declaration->fields.end(), [&](const Field& field) {
                                                   return structurally_copy(
                                                       substitute(field.type, substitutions));
                                               });
                        };
                        if (bound == "Copy" && structurally_copy(argument)) {
                            continue;
                        }
                        if (!implementsTrait(argument, bound) &&
                            !boundProvable(program_, *this, argument, bound, impl)) {
                            diagnostics.push_back({"E0304",
                                                   "trait argument `" + typeName(argument) +
                                                       "` does not satisfy `" + bound + "`",
                                                   "impl"});
                        }
                    }
                }
            }
        }
        Type outer_type = impl.self_type;
        while (outer_type.kind == Type::Kind::Reference && !outer_type.arguments.empty()) {
            outer_type = outer_type.arguments.front();
        }
        const NominalType* outer =
            outer_type.kind == Type::Kind::Nominal ? findType(program_, outer_type.name) : nullptr;
        if (!trait->package_local && (outer == nullptr || !outer->package_local)) {
            diagnostics.push_back({"E0304",
                                   "orphan implementation of foreign trait `" + impl.trait_name +
                                       "` for foreign type `" + typeName(impl.self_type) + "`",
                                   typeName(impl.self_type)});
        }
        std::set<std::string> parameters(impl.type_parameters.begin(), impl.type_parameters.end());
        if (parameters.size() != impl.type_parameters.size()) {
            diagnostics.push_back(
                {"E0202", "duplicate type parameter on implementation", typeName(impl.self_type)});
        }
        validBounds(program_, impl.parameter_bounds, impl.type_parameters.size(), diagnostics,
                    typeName(impl.self_type));
        validType(program_, impl.self_type, parameters, diagnostics, typeName(impl.self_type));

        Substitutions self_substitutions;
        self_substitutions["Self"] = impl.self_type;
        Substitutions substitutions = self_substitutions;
        for (std::size_t argument_index = 0; argument_index < trait->type_parameters.size() &&
                                             argument_index < impl.trait_arguments.size();
             ++argument_index) {
            substitutions[trait->type_parameters[argument_index]] =
                impl.trait_arguments[argument_index];
        }
        std::map<std::string, const MethodSignature*> provided;
        for (const MethodSignature& method : impl.methods) {
            if (!provided.emplace(method.name, &method).second) {
                diagnostics.push_back({"E0304",
                                       "duplicate implementation method `" + method.name + "`",
                                       typeName(impl.self_type)});
            }
            validBounds(program_, method.parameter_bounds, method.type_parameters.size(),
                        diagnostics, typeName(impl.self_type));
            validSignature(program_, method, parameters, diagnostics, typeName(impl.self_type));
        }
        if (!is_drop) {
            std::size_t fresh_counter = 0;
            for (const MethodSignature& expected_original : trait->methods) {
                const MethodSignature expected = freshenMethod(expected_original, fresh_counter);
                const auto found = provided.find(expected.name);
                if (found == provided.end()) {
                    diagnostics.push_back({"E0304", "missing trait method `" + expected.name + "`",
                                           typeName(impl.self_type)});
                    continue;
                }
                Substitutions expected_substitutions = substitutions;
                MethodSignature expected_substituted = expected;
                expected_substituted.parameters = [&] {
                    std::vector<Type> result;
                    result.reserve(expected.parameters.size());
                    for (const Type& type : expected.parameters) {
                        result.push_back(substitute(type, expected_substitutions));
                    }
                    return result;
                }();
                expected_substituted.result = substitute(expected.result, expected_substitutions);
                MethodSignature provided_fresh = freshenMethod(*found->second, fresh_counter);
                MethodSignature provided_substituted = provided_fresh;
                provided_substituted.parameters.clear();
                for (const Type& type : provided_fresh.parameters) {
                    provided_substituted.parameters.push_back(substitute(type, self_substitutions));
                }
                provided_substituted.result = substitute(provided_fresh.result, self_substitutions);
                if (!sameSignature(provided_substituted, expected_substituted)) {
                    diagnostics.push_back(
                        {"E0304",
                         "method `" + expected.name + "` does not match the trait signature",
                         typeName(impl.self_type)});
                }
            }
            for (const auto& [name, method] : provided) {
                if (std::none_of(
                        trait->methods.begin(), trait->methods.end(),
                        [&](const MethodSignature& expected) { return expected.name == name; })) {
                    diagnostics.push_back({"E0304", "extra implementation method `" + name + "`",
                                           typeName(impl.self_type)});
                }
            }
        }
        for (std::size_t j = 0; j < i; ++j) {
            const TraitImpl& previous = program_.trait_impls[j];
            bool same_trait_arguments =
                previous.trait_arguments.size() == impl.trait_arguments.size();
            for (std::size_t k = 0; same_trait_arguments && k < impl.trait_arguments.size(); ++k) {
                same_trait_arguments = unify(previous.trait_arguments[k], impl.trait_arguments[k]);
            }
            if (previous.trait_name == impl.trait_name && same_trait_arguments &&
                unify(previous.self_type, impl.self_type)) {
                diagnostics.push_back({"E0304",
                                       "overlapping implementations of trait `" + impl.trait_name +
                                           "` for `" + typeName(previous.self_type) + "` and `" +
                                           typeName(impl.self_type) + "`",
                                       typeName(impl.self_type)});
            }
        }
    }

    for (const NominalType& type : program_.types) {
        if (!type.user_drop) {
            continue;
        }
        if (!type.package_local) {
            diagnostics.push_back(
                {"E0304", "foreign type `" + type.name + "` cannot declare a user destructor",
                 type.name});
        } else if (std::none_of(drop_types.begin(), drop_types.end(), [&](const std::string& key) {
                       return key == type.name || key.rfind(type.name + "<", 0) == 0;
                   })) {
            diagnostics.push_back(
                {"E0304",
                 "type `" + type.name + "` declares a destructor without a valid Drop impl",
                 type.name});
        }
    }
    for (const std::string& name : drop_types) {
        const std::string base = name.substr(0, name.find('<'));
        const NominalType* type = findType(program_, base);
        if (type != nullptr && !type->user_drop) {
            diagnostics.push_back(
                {"E0304", "Drop impl for `" + name + "` lacks the user_drop marker", name});
        }
    }
    return diagnostics;
}

bool GenericChecker::implementsTrait(const Type& type, const std::string& trait_name,
                                     const std::vector<Type>& trait_arguments) const {
    if (trait_name == "Copy") {
        return isCopy(type);
    }
    if (trait_name == "Drop") {
        if (type.kind != Type::Kind::Nominal) {
            return false;
        }
        const NominalType* declaration = findType(program_, type.name);
        const TraitDecl* trait = findTrait(program_, "Drop");
        if (declaration == nullptr || trait == nullptr || !declaration->package_local ||
            !declaration->user_drop || !trait_arguments.empty()) {
            return false;
        }
        std::size_t matches = 0;
        for (const TraitImpl& impl : program_.trait_impls) {
            if (impl.trait_name != "Drop" || !dropImplShape(program_, *trait, impl)) {
                continue;
            }
            Substitutions bindings;
            bindings["Self"] = type;
            if (!matchType(impl.self_type, type, bindings) ||
                !boundsSatisfied(*this, impl.type_parameters, impl.parameter_bounds, bindings)) {
                continue;
            }
            const Type concrete = substitute(impl.self_type, bindings);
            if (typeValid(program_, concrete)) {
                ++matches;
            }
        }
        return matches == 1;
    }
    if (trait_name == "Fn" || trait_name == "FnMut" || trait_name == "FnOnce") {
        if (type.kind != Type::Kind::Closure) {
            return false;
        }
        const auto rank = [](CallableCapability capability) {
            switch (capability) {
            case CallableCapability::Fn:
                return 0;
            case CallableCapability::FnMut:
                return 1;
            case CallableCapability::FnOnce:
                return 2;
            case CallableCapability::None:
                return 3;
            }
            return 3;
        };
        const int actual = rank(type.callable);
        const int required = trait_name == "Fn" ? 0 : (trait_name == "FnMut" ? 1 : 2);
        return actual <= required;
    }
    std::size_t matches = 0;
    for (const TraitImpl& impl : program_.trait_impls) {
        if (impl.trait_name != trait_name) {
            continue;
        }
        Substitutions bindings;
        bindings["Self"] = type;
        if (!matchType(impl.self_type, type, bindings)) {
            continue;
        }
        const TraitDecl* trait = findTrait(program_, trait_name);
        if (trait == nullptr || impl.trait_arguments.size() != trait->type_parameters.size() ||
            trait_arguments.size() != impl.trait_arguments.size()) {
            continue;
        }
        Substitutions trait_bindings = bindings;
        bool trait_arguments_match = true;
        for (std::size_t i = 0; i < impl.trait_arguments.size(); ++i) {
            if (!matchType(impl.trait_arguments[i], trait_arguments[i], trait_bindings)) {
                trait_arguments_match = false;
                break;
            }
        }
        if (!trait_arguments_match) {
            continue;
        }
        for (const std::string& parameter : impl.type_parameters) {
            const auto found = trait_bindings.find(parameter);
            if (found != trait_bindings.end()) {
                bindings[parameter] = found->second;
            }
        }
        for (std::size_t i = 0; i < impl.trait_arguments.size(); ++i) {
            trait_bindings[trait->type_parameters[i]] =
                substitute(impl.trait_arguments[i], trait_bindings);
        }
        if (!allParametersBound(impl.type_parameters, bindings) ||
            !boundsSatisfied(*this, impl.type_parameters, impl.parameter_bounds, bindings) ||
            !traitParameterBoundsSatisfied(*this, *trait, trait_arguments, trait_bindings)) {
            continue;
        }
        const Type concrete = substitute(impl.self_type, bindings);
        if (typeValid(program_, concrete)) {
            ++matches;
        }
    }
    return matches == 1;
}

MethodResolution
GenericChecker::resolveMethod(const Type& receiver, const std::string& name,
                              const std::vector<Type>& arguments, bool needs_mutable_receiver,
                              const std::vector<std::string>& traits_in_scope) const {
    std::size_t fresh_counter = 0;
    const auto matches =
        [&](const MethodSignature& original,
            Substitutions bindings) -> std::optional<std::pair<MethodSignature, Substitutions>> {
        if (original.name != name || original.receiver == ReceiverKind::None ||
            original.parameters.size() != arguments.size()) {
            return std::nullopt;
        }
        if (original.receiver == ReceiverKind::Mutable && !needs_mutable_receiver) {
            return std::nullopt;
        }
        const MethodSignature method = freshenMethod(original, fresh_counter);
        for (std::size_t i = 0; i < arguments.size(); ++i) {
            if (!matchType(substitute(method.parameters[i], bindings), arguments[i], bindings)) {
                return std::nullopt;
            }
        }
        if (!allParametersBound(method.type_parameters, bindings) ||
            !boundsSatisfied(*this, method.type_parameters, method.parameter_bounds, bindings)) {
            return std::nullopt;
        }
        return std::make_pair(method, bindings);
    };

    std::vector<MethodSignature> inherent;
    for (const InherentImpl& impl : program_.inherent_impls) {
        Substitutions bindings;
        bindings["Self"] = receiver;
        if (!matchType(impl.self_type, receiver, bindings) ||
            !allParametersBound(impl.type_parameters, bindings) ||
            !boundsSatisfied(*this, impl.type_parameters, impl.parameter_bounds, bindings)) {
            continue;
        }
        for (const MethodSignature& method : impl.methods) {
            if (const auto matched = matches(method, bindings)) {
                MethodSignature substituted = matched->first;
                substituted.parameters.clear();
                for (const Type& parameter : matched->first.parameters) {
                    substituted.parameters.push_back(substitute(parameter, matched->second));
                }
                substituted.result = substitute(matched->first.result, matched->second);
                inherent.push_back(substituted);
            }
        }
    }
    if (!inherent.empty()) {
        MethodResolution result;
        result.found = true;
        result.ambiguous = inherent.size() > 1;
        result.inherent = true;
        result.signature = inherent.front();
        return result;
    }

    std::vector<std::pair<std::string, MethodSignature>> candidates;
    for (const TraitImpl& impl : program_.trait_impls) {
        Substitutions bindings;
        bindings["Self"] = receiver;
        if (!matchType(impl.self_type, receiver, bindings)) {
            continue;
        }
        const TraitDecl* trait = findTrait(program_, impl.trait_name);
        if (trait != nullptr && impl.trait_arguments.size() != trait->type_parameters.size()) {
            continue;
        }
        if (!traits_in_scope.empty() && std::find(traits_in_scope.begin(), traits_in_scope.end(),
                                                  impl.trait_name) == traits_in_scope.end()) {
            continue;
        }
        for (const MethodSignature& method : impl.methods) {
            if (const auto matched = matches(method, bindings)) {
                if (!allParametersBound(impl.type_parameters, matched->second) ||
                    !boundsSatisfied(*this, impl.type_parameters, impl.parameter_bounds,
                                     matched->second) ||
                    (trait != nullptr &&
                     !traitParameterBoundsSatisfied(*this, *trait, impl.trait_arguments,
                                                    matched->second))) {
                    continue;
                }
                MethodSignature substituted = matched->first;
                substituted.parameters.clear();
                for (const Type& parameter : matched->first.parameters) {
                    substituted.parameters.push_back(substitute(parameter, matched->second));
                }
                substituted.result = substitute(matched->first.result, matched->second);
                candidates.emplace_back(impl.trait_name, substituted);
            }
        }
    }
    MethodResolution result;
    if (candidates.empty()) {
        return result;
    }
    result.found = true;
    result.ambiguous = candidates.size() > 1;
    result.trait_name = candidates.front().first;
    result.signature = candidates.front().second;
    return result;
}

MethodResolution
GenericChecker::resolveAssociated(const Type& receiver, const std::string& name,
                                  const std::vector<Type>& arguments,
                                  const std::vector<std::string>& traits_in_scope) const {
    (void)traits_in_scope;
    std::size_t fresh_counter = 0;
    std::vector<MethodSignature> candidates;
    for (const InherentImpl& impl : program_.inherent_impls) {
        Substitutions bindings;
        bindings["Self"] = receiver;
        if (!matchType(impl.self_type, receiver, bindings) ||
            !allParametersBound(impl.type_parameters, bindings) ||
            !boundsSatisfied(*this, impl.type_parameters, impl.parameter_bounds, bindings)) {
            continue;
        }
        for (const MethodSignature& original : impl.methods) {
            if (original.name != name || original.receiver != ReceiverKind::None ||
                original.parameters.size() != arguments.size()) {
                continue;
            }
            const MethodSignature method = freshenMethod(original, fresh_counter);
            Substitutions matched = bindings;
            bool ok = true;
            for (std::size_t i = 0; i < arguments.size(); ++i) {
                if (!matchType(substitute(method.parameters[i], matched), arguments[i], matched)) {
                    ok = false;
                    break;
                }
            }
            if (!ok || !allParametersBound(method.type_parameters, matched) ||
                !boundsSatisfied(*this, method.type_parameters, method.parameter_bounds, matched)) {
                continue;
            }
            MethodSignature substituted = method;
            substituted.parameters.clear();
            for (const Type& parameter : method.parameters) {
                substituted.parameters.push_back(substitute(parameter, matched));
            }
            substituted.result = substitute(method.result, matched);
            candidates.push_back(substituted);
        }
    }
    MethodResolution result;
    if (candidates.empty()) {
        return result;
    }
    result.found = true;
    result.ambiguous = candidates.size() > 1;
    result.inherent = true;
    result.signature = candidates.front();
    return result;
}
MonomorphizationResult GenericChecker::monomorphize(const std::string& function_name,
                                                    const std::vector<Type>& arguments,
                                                    MonomorphizationLimits limits) {
    MonomorphizationResult result;
    const GenericFunction* root = findFunction(program_, function_name);
    if (root == nullptr) {
        result.diagnostics.push_back(
            {"E0302", "unknown function `" + function_name + "`", "package"});
        return result;
    }
    if (root->type_parameters.size() != arguments.size()) {
        result.diagnostics.push_back(
            {"E0302", "wrong number of type arguments for `" + function_name + "`", function_name});
        return result;
    }

    const std::size_t starting_code = package_code_size_;
    std::set<std::string> active;
    std::set<std::string> diagnostic_keys;
    auto report = [&](const std::string& code, const std::string& message,
                      const std::string& context) {
        if (diagnostic_keys.insert(code + "|" + message + "|" + context).second) {
            result.diagnostics.push_back({code, message, context});
        }
    };

    std::function<void(const GenericFunction*, const std::vector<Type>&, std::size_t)> visit;
    visit = [&](const GenericFunction* function, const std::vector<Type>& concrete_args,
                std::size_t depth) {
        const std::string key = instanceKey(function->name, concrete_args);
        if (active.contains(key)) {
            report("E0703", "monomorphization recursion cycle at `" + key + "`", function->name);
            result.hit_limit = true;
            return;
        }
        if (package_instances_.contains(key)) {
            return;
        }
        if (depth >= limits.max_depth) {
            report("E0703", "monomorphization recursion depth limit exceeded", function->name);
            result.hit_limit = true;
            return;
        }
        if (package_instances_.size() >= limits.max_instances) {
            report("E0703", "monomorphization instance budget exceeded", function->name);
            result.hit_limit = true;
            return;
        }
        if (function->type_parameters.size() != concrete_args.size()) {
            report("E0302", "wrong number of type arguments for `" + function->name + "`",
                   function->name);
            return;
        }
        Substitutions substitutions;
        for (std::size_t i = 0; i < function->type_parameters.size(); ++i) {
            substitutions[function->type_parameters[i]] = concrete_args[i];
        }
        bool bounds_ok = true;
        for (std::size_t i = 0; i < concrete_args.size(); ++i) {
            if (i >= function->parameter_bounds.size()) {
                continue;
            }
            for (const std::string& bound : function->parameter_bounds[i]) {
                if (!implementsTrait(concrete_args[i], bound)) {
                    report("E0304",
                           "type `" + typeName(concrete_args[i]) + "` does not implement `" +
                               bound + "`",
                           function->name);
                    bounds_ok = false;
                }
            }
        }
        if (!bounds_ok) {
            return;
        }
        const std::size_t cost = std::max<std::size_t>(function->cost, 1);
        if (package_code_size_ + cost > limits.max_code_size) {
            report("E0703", "monomorphization code-size budget exceeded", function->name);
            result.hit_limit = true;
            return;
        }

        Instance instance;
        instance.name = function->name;
        instance.arguments = concrete_args;
        for (const Type& parameter : function->parameters) {
            instance.parameters.push_back(substitute(parameter, substitutions));
        }
        instance.result = substitute(function->result, substitutions);
        result.instances.push_back(std::move(instance));
        package_instances_.insert(key);
        package_code_size_ += cost;

        active.insert(key);
        for (const Call& call : function->calls) {
            const GenericFunction* callee = findFunction(program_, call.callee);
            if (callee == nullptr) {
                report("E0302", "unknown function `" + call.callee + "`", function->name);
                continue;
            }
            std::vector<Type> concrete;
            concrete.reserve(call.arguments.size());
            for (const Type& argument : call.arguments) {
                concrete.push_back(substitute(argument, substitutions));
            }
            if (callee->type_parameters.size() != concrete.size()) {
                report("E0302", "wrong number of type arguments in call to `" + call.callee + "`",
                       function->name);
                continue;
            }
            visit(callee, concrete, depth + 1);
        }
        active.erase(key);
    };

    visit(root, arguments, 0);
    result.code_size = package_code_size_ - starting_code;
    return result;
}

bool GenericChecker::isCopy(const Type& type) const {
    switch (type.kind) {
    case Type::Kind::Primitive:
        return true;
    case Type::Kind::Reference:
        return !type.arguments.empty() && !type.mutable_reference;
    case Type::Kind::Array:
        return !type.arguments.empty() && isCopy(type.arguments.front());
    case Type::Kind::Parameter:
        return false;
    case Type::Kind::Closure:
        return !type.closure_has_captures;
    case Type::Kind::Nominal: {
        const NominalType* declaration = findType(program_, type.name);
        if (declaration == nullptr || declaration->user_drop || type.name == "Vec" ||
            type.name == "String") {
            return false;
        }
        Substitutions substitutions;
        for (std::size_t i = 0;
             i < declaration->type_parameters.size() && i < type.arguments.size(); ++i) {
            substitutions[declaration->type_parameters[i]] = type.arguments[i];
        }
        if (declaration->enum_type) {
            return std::all_of(
                declaration->variants.begin(), declaration->variants.end(),
                [&](const Type& payload) { return isCopy(substitute(payload, substitutions)); });
        }
        return std::all_of(
            declaration->fields.begin(), declaration->fields.end(),
            [&](const Field& field) { return isCopy(substitute(field.type, substitutions)); });
    }
    }
    return false;
}

bool GenericChecker::needsDrop(const Type& type) const {
    switch (type.kind) {
    case Type::Kind::Primitive:
    case Type::Kind::Parameter:
    case Type::Kind::Reference:
        return false;
    case Type::Kind::Closure:
        return type.closure_needs_drop;
    case Type::Kind::Array:
        return !type.arguments.empty() && needsDrop(type.arguments.front());
    case Type::Kind::Nominal: {
        const NominalType* declaration = findType(program_, type.name);
        if (declaration == nullptr) {
            return false;
        }
        if (declaration->user_drop || type.name == "Vec" || type.name == "String") {
            return true;
        }
        Substitutions substitutions;
        for (std::size_t i = 0;
             i < declaration->type_parameters.size() && i < type.arguments.size(); ++i) {
            substitutions[declaration->type_parameters[i]] = type.arguments[i];
        }
        if (declaration->enum_type) {
            return std::any_of(
                declaration->variants.begin(), declaration->variants.end(),
                [&](const Type& payload) { return needsDrop(substitute(payload, substitutions)); });
        }
        return std::any_of(
            declaration->fields.begin(), declaration->fields.end(),
            [&](const Field& field) { return needsDrop(substitute(field.type, substitutions)); });
    }
    }
    return false;
}

} // namespace langc::sema
