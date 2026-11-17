#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace langc::sema {

inline constexpr std::uint32_t kNoTypeId = static_cast<std::uint32_t>(-1);

enum class Primitive : std::uint8_t { I32, Bool, Unit };

enum class CallableCapability : std::uint8_t { None, Fn, FnMut, FnOnce };
enum class ReceiverKind : std::uint8_t { None, Value, Shared, Mutable };

struct Type {
    enum class Kind : std::uint8_t { Primitive, Nominal, Parameter, Reference, Array, Closure };

    Kind kind = Kind::Primitive;
    Primitive primitive = Primitive::Unit;
    std::string name; // nominal or generic parameter name
    std::vector<Type> arguments;
    bool mutable_reference = false;
    std::uint64_t array_length = 0;
    CallableCapability callable = CallableCapability::None;
    bool closure_has_captures = false;
    bool closure_needs_drop = false;

    static Type scalar(Primitive value);
    static Type nominal(std::string name, std::vector<Type> arguments = {});
    static Type parameter(std::string name);
    static Type reference(Type pointee, bool mutable_reference);
    static Type array(Type element, std::uint64_t length);
    static Type closure(CallableCapability capability, bool has_captures = false,
                        bool needs_drop = false);

    friend bool operator==(const Type& left, const Type& right) noexcept;
};

struct Field {
    std::string name;
    Type type;
};

struct NominalType {
    std::string name;
    std::vector<std::string> type_parameters;
    std::vector<Field> fields;
    std::vector<Type> variants; // enum payloads; empty for a struct
    bool enum_type = false;
    bool package_local = true;
    bool user_drop = false;
};

struct MethodSignature {
    std::string name;
    ReceiverKind receiver = ReceiverKind::Shared;
    bool unsafe_fn = false;
    std::vector<std::string> type_parameters;
    std::vector<std::vector<std::string>> parameter_bounds;
    std::vector<Type> parameters;
    Type result;
};

struct TraitDecl {
    std::string name;
    std::vector<MethodSignature> methods;
    std::vector<std::string> type_parameters;
    std::vector<std::vector<std::string>> parameter_bounds;
    bool package_local = true;
    bool builtin = false;
};

struct TraitImpl {
    std::string trait_name;
    std::vector<Type> trait_arguments;
    Type self_type;
    std::vector<std::string> type_parameters;
    std::vector<std::vector<std::string>> parameter_bounds;
    std::vector<MethodSignature> methods;
    bool package_local = true;
};

struct InherentImpl {
    Type self_type;
    std::vector<std::string> type_parameters;
    std::vector<std::vector<std::string>> parameter_bounds;
    std::vector<MethodSignature> methods;
    bool package_local = true;
};

struct Call {
    std::string callee;
    std::vector<Type> arguments;
};

struct GenericFunction {
    std::string name;
    std::vector<std::string> type_parameters;
    std::vector<std::vector<std::string>> parameter_bounds; // per type parameter
    std::vector<Type> parameters;
    Type result;
    std::vector<Call> calls;
    std::uint32_t cost = 1;
};

struct Program {
    std::vector<NominalType> types;
    std::vector<TraitDecl> traits;
    std::vector<GenericFunction> functions;
    std::vector<InherentImpl> inherent_impls;
    std::vector<TraitImpl> trait_impls;
};

struct GenericDiagnostic {
    std::string code;
    std::string message;
    std::string context;
};

struct MethodResolution {
    bool found = false;
    bool ambiguous = false;
    bool inherent = false;
    std::string trait_name;
    MethodSignature signature;
};

struct Instance {
    std::string name;
    std::vector<Type> arguments;
    std::vector<Type> parameters;
    Type result;
};

struct MonomorphizationResult {
    std::vector<Instance> instances;
    std::vector<GenericDiagnostic> diagnostics;
    std::size_t code_size = 0;
    bool hit_limit = false;
};

struct MonomorphizationLimits {
    std::size_t max_instances = 10000;
    std::size_t max_depth = 64;
    std::size_t max_code_size = 8192;
};

class GenericChecker {
  public:
    explicit GenericChecker(const Program& program) : program_(program) {}

    [[nodiscard]] std::vector<GenericDiagnostic> check() const;
    [[nodiscard]] MethodResolution
    resolveMethod(const Type& receiver, const std::string& name,
                  const std::vector<Type>& arguments = {}, bool needs_mutable_receiver = false,
                  const std::vector<std::string>& traits_in_scope = {}) const;
    [[nodiscard]] MethodResolution
    resolveAssociated(const Type& receiver, const std::string& name,
                      const std::vector<Type>& arguments = {},
                      const std::vector<std::string>& traits_in_scope = {}) const;
    [[nodiscard]] MonomorphizationResult monomorphize(const std::string& function,
                                                      const std::vector<Type>& arguments,
                                                      MonomorphizationLimits limits = {});
    [[nodiscard]] bool implementsTrait(const Type& type, const std::string& trait_name,
                                       const std::vector<Type>& trait_arguments = {}) const;
    [[nodiscard]] bool isCopy(const Type& type) const;
    [[nodiscard]] bool needsDrop(const Type& type) const;

  private:
    const Program& program_;
    std::set<std::string> package_instances_;
    std::size_t package_code_size_ = 0;
};

[[nodiscard]] std::string typeName(const Type& type);

} // namespace langc::sema
