#include "mlirgen.h"

#include <cctype>
#include <cmath>
#include <iterator>
#include <map>
#include <string>

#include "parser/ast.hpp"
#include "parser/visitor.hpp"
#include "semantic/symtab.hpp"
#include "semantic/types.hpp"

#include "dialect/VyomaDialect.h"

#include "mlir/Dialect/Arith/IR/Arith.h"
#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/Dialect/MemRef/IR/MemRef.h"
#include "mlir/Dialect/SCF/IR/SCF.h"
#include "mlir/IR/Builders.h"
#include "mlir/IR/BuiltinTypes.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/IR/Matchers.h"
#include "mlir/IR/PatternMatch.h"
#include "mlir/IR/Verifier.h"
#include "mlir/Interfaces/SideEffectInterfaces.h"
#include "mlir/Transforms/GreedyPatternRewriteDriver.h"
#include "llvm/ADT/ScopedHashTable.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/Support/MathExtras.h"

namespace vyoma {
namespace mlirgen {

using K = semantic::TypeKind;

namespace {

// ===========================================================================
// Vyoma dialect operation names
// ===========================================================================
namespace opname {
inline constexpr llvm::StringLiteral Sweep("vyoma.sweep");
inline constexpr llvm::StringLiteral Yield("vyoma.yield");
inline constexpr llvm::StringLiteral SatPosition("vyoma.sat_position");
inline constexpr llvm::StringLiteral OrbitPrep("vyoma.orbit_prep");
inline constexpr llvm::StringLiteral OrbitEval("vyoma.orbit_eval");
inline constexpr llvm::StringLiteral FrameMatrix("vyoma.frame_matrix");
inline constexpr llvm::StringLiteral Rotate("vyoma.rotate");
inline constexpr llvm::StringLiteral StationPosition("vyoma.station_position");
inline constexpr llvm::StringLiteral Elevation("vyoma.elevation");
inline constexpr llvm::StringLiteral SinElevation("vyoma.sin_elevation");
inline constexpr llvm::StringLiteral TimeGrid("vyoma.timegrid");
inline constexpr llvm::StringLiteral Call("vyoma.call");
inline constexpr llvm::StringLiteral Construct("vyoma.construct");
inline constexpr llvm::StringLiteral GetField("vyoma.get_field");
inline constexpr llvm::StringLiteral Symbol("vyoma.symbol");
inline constexpr llvm::StringLiteral MakeArray("vyoma.make_array");
inline constexpr llvm::StringLiteral Index("vyoma.index");
inline constexpr llvm::StringLiteral ConstString("vyoma.const_string");
inline constexpr llvm::StringLiteral Cast("vyoma.cast");
}  // namespace opname

const char* domainName(K k) {
    switch (k) {
        case K::String: return "string";
        case K::TimeGrid: return "timegrid";
        case K::Frame: return "frame";
        case K::Orbit: return "orbit";
        case K::FOV: return "fov";
        case K::Sensor: return "sensor";
        case K::AttitudeLaw: return "attitude_law";
        case K::Satellite: return "satellite";
        case K::GroundStation: return "ground_station";
        case K::Target: return "target";
        case K::Constellation: return "constellation";
        case K::GroundNetwork: return "ground_network";
        case K::GroundAsset: return "ground_asset";
        default: return nullptr;
    }
}

std::string lowered(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string mnemonicOf(const semantic::Type* t) {
    if (!t) return "unknown";
    switch (t->kind) {
        case K::Int: return "i64";
        case K::Boolean: return "i1";
        case K::Double:
        case K::Distance:
        case K::Angle:
        case K::Duration:
        case K::Epoch: return "f64";
        case K::Array: {
            if (!t->elem_type || t->elem_type->kind == K::Error ||
                t->elem_type->kind == K::Void)
                return "unknown";

            std::string elem = mnemonicOf(t->elem_type);
            if (elem == "unknown") return "unknown";

            return "array<" + elem + ">";
        }
        case K::SpatialVector: {
            std::string frame = lowered(semantic::frame_to_string(t->frame));
            if (frame != "eci" && frame != "ecef" &&
                frame != "enu" && frame != "body")
                return "unknown";

            return "vector<" + frame + ">";
        }
        default:
            if (const char* n = domainName(t->kind)) return n;
            return "unknown";
    }
}

bool kindFromName(const std::string& name, K& out) {
    static const std::map<std::string, K> kinds = {
        {"Int", K::Int}, {"Double", K::Double}, {"Boolean", K::Boolean},
        {"String", K::String}, {"Void", K::Void}, {"Distance", K::Distance},
        {"Angle", K::Angle}, {"Duration", K::Duration}, {"Epoch", K::Epoch},
        {"TimeGrid", K::TimeGrid}, {"Frame", K::Frame}, {"Orbit", K::Orbit},
        {"FOV", K::FOV}, {"Sensor", K::Sensor}, {"AttitudeLaw", K::AttitudeLaw},
        {"Satellite", K::Satellite}, {"GroundStation", K::GroundStation},
        {"Target", K::Target}, {"Constellation", K::Constellation},
        {"GroundNetwork", K::GroundNetwork}, {"GroundAsset", K::GroundAsset},
        {"Array", K::Array}, {"SpatialVector", K::SpatialVector}};
    auto it = kinds.find(name);
    if (it == kinds.end()) return false;
    out = it->second;
    return true;
}

std::string mnemonicOf(const TypeNode* t) {
    K kind;
    if (!t || !kindFromName(t->type_name, kind)) return "unknown";
    switch (kind) {
        case K::Int: return "i64";
        case K::Boolean: return "i1";
        case K::Double:
        case K::Distance:
        case K::Angle:
        case K::Duration:
        case K::Epoch: return "f64";
        case K::Array: {
            if (t->type_params.size() != 1 || !t->type_params[0])
                return "unknown";

            std::string elem = mnemonicOf(t->type_params[0]);
            if (elem == "unknown") return "unknown";

            return "array<" + elem + ">";
        }
        case K::SpatialVector: {
            if (t->type_params.size() != 1 || !t->type_params[0])
                return "unknown";

            const std::string& n = t->type_params[0]->type_name;
            auto pos = n.rfind("::");
            std::string frame = lowered(
                pos == std::string::npos ? n : n.substr(pos + 2));

            if (frame != "eci" && frame != "ecef" &&
                frame != "enu" && frame != "body")
                return "unknown";

            return "vector<" + frame + ">";
        }
        default:
            if (const char* n = domainName(kind)) return n;
            return "unknown";
    }
}

bool parseQuantity(llvm::StringRef lexeme, K kind, double& out) {
    size_t i = lexeme.size();
    while (i > 0 && std::isalpha(static_cast<unsigned char>(lexeme[i - 1]))) --i;
    llvm::StringRef num = lexeme.take_front(i);
    llvm::StringRef unit = lexeme.drop_front(i);

    double value;
    if (num.empty() || num.getAsDouble(value)) return false;

    struct Entry { const char* unit; double scale; };
    static const Entry distance[] = {{"m", 1.0}, {"km", 1e3}, {"cm", 1e-2}, {"mm", 1e-3}};
    static const Entry angle[] = {{"rad", 1.0}, {"deg", llvm::numbers::pi / 180.0}};
    static const Entry duration[] = {
        {"s", 1.0}, {"ms", 1e-3}, {"min", 60.0},
        {"h", 3600.0}, {"hours", 3600.0},
        {"d", 86400.0}, {"days", 86400.0}};

    auto lookup = [&](const Entry* table, size_t n) {
        for (size_t k = 0; k < n; ++k) {
            if (unit == table[k].unit) {
                out = value * table[k].scale;
                return true;
            }
        }
        return false;
    };
    switch (kind) {
        case K::Distance: return lookup(distance, std::size(distance));
        case K::Angle: return lookup(angle, std::size(angle));
        case K::Duration: return lookup(duration, std::size(duration));
        default: return false;
    }
}

bool isSpatialVectorType(mlir::Type ty) {
    auto opq = mlir::dyn_cast<mlir::OpaqueType>(ty);
    return opq && opq.getDialectNamespace() == "vyoma" &&
           opq.getTypeData().starts_with("vector<");
}

class IdentifierProbe final : public ASTVisitor {
public:
    IdentifierNode* result = nullptr;

    void visit(IdentifierNode* node) override { result = node; }
    void visit(ProgramNode*) override {}
    void visit(BlockNode*) override {}
    void visit(VarDeclNode*) override {}
    void visit(AssignNode*) override {}
    void visit(ExprStmtNode*) override {}
    void visit(SweepStmtNode*) override {}
    void visit(WhenStmtNode*) override {}
    void visit(LiteralNode*) override {}
    void visit(BinaryExprNode*) override {}
    void visit(UnaryExprNode*) override {}
    void visit(ArrayLiteralNode*) override {}
    void visit(ArrayIndexNode*) override {}
    void visit(AttributeAccessNode*) override {}
    void visit(MethodCallNode*) override {}
    void visit(FunctionCallNode*) override {}
    void visit(TypeConstructorNode*) override {}
    void visit(StructInitNode*) override {}
    void visit(TimeGridNode*) override {}
    void visit(TypeNode*) override {}
    void visit(Argument*) override {}
    void visit(FieldInit*) override {}
    void visit(SweepAxis*) override {}
};

IdentifierNode* findIdentifier(ASTNode* node) {
    if (!node) return nullptr;
    IdentifierProbe probe;
    node->accept(&probe);
    return probe.result;
}

class Generator : public ASTVisitor {
public:
    Generator(mlir::MLIRContext& ctx, llvm::StringRef source)
        : context(ctx), builder(&ctx), sourceName(source.str()) {
        module = mlir::OwningOpRef<mlir::ModuleOp>(mlir::ModuleOp::create(builder.getUnknownLoc()));
    }

    mlir::OwningOpRef<mlir::ModuleOp> run(ProgramNode* root) {
        hadError = false;
        if (!root) return nullptr;
        root->accept(this);
        if (hadError) return nullptr;
        if (mlir::failed(mlir::verify(module->getOperation()))) return nullptr;
        return std::move(module);
    }

    void visit(ProgramNode* node) override {
        mlir::Location l = locOf(node);
        builder.setInsertionPointToStart(module->getBody());

        auto funcType = builder.getFunctionType({}, {builder.getI32Type()});
        auto function = builder.create<mlir::func::FuncOp>(l, "vyoma_main", funcType);
        entryBlock = function.addEntryBlock();
        builder.setInsertionPointToStart(entryBlock);

        {
            llvm::ScopedHashTableScope<llvm::StringRef, mlir::Value> scope(symbolTable);
            for (auto* stmt : node->statements)
                if (stmt) stmt->accept(this);
        }

        builder.setInsertionPointToEnd(entryBlock);
        auto zero = builder.create<mlir::arith::ConstantIntOp>(l, 0, 32);
        builder.create<mlir::func::ReturnOp>(l, mlir::ValueRange{zero});
    }

    void visit(BlockNode* node) override {
        llvm::ScopedHashTableScope<llvm::StringRef, mlir::Value> scope(symbolTable);
        for (auto* stmt : node->statements)
            if (stmt) stmt->accept(this);
    }

    void visit(VarDeclNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Type ty = lowerTypeNode(node->type, l);
        if (!ty) return;

        // Domain types (OpaqueType) cannot be stored in a standard MemRef.
        // Scalars (Int, Double, Boolean, Duration, Angle, Distance, Epoch) are valid MemRef element types
        // and get allocated a stack slot so they can be reassigned.
        if (!mlir::MemRefType::isValidElementType(ty)) {
            if (!node->initializer) {
                fail(l) << "variable '" << node->var_name << "' of type " << node->type->type_name
                        << " requires an initializer";
                return;
            }
            mlir::Value init = coerce(l, evalValue(node->initializer), ty);
            if (!init) return;
            symbolTable.insert(node->var_name, init);
            return;
        }

        mlir::Value init;
        if (node->initializer) {
            init = coerce(l, evalValue(node->initializer), ty);
            if (!init) return;
        } else {
            init = builder.create<mlir::arith::ConstantOp>(
                l, mlir::cast<mlir::TypedAttr>(builder.getZeroAttr(ty)));
        }
        mlir::Value slot = createSlot(l, ty);
        builder.create<mlir::memref::StoreOp>(l, init, slot);
        symbolTable.insert(node->var_name, slot);
    }

    void visit(AssignNode* node) override {
        mlir::Location l = locOf(node);
        auto* id = findIdentifier(node->lvalue);
        if (!id) {
            fail(l) << "only plain variables are assignable for now (no field or element assignment)";
            return;
        }
        mlir::Value slot = symbolTable.lookup(id->name);
        if (!slot) {
            fail(l) << "assignment to undeclared variable '" << id->name << "'";
            return;
        }
        auto memTy = mlir::dyn_cast<mlir::MemRefType>(slot.getType());
        if (!memTy) {
            fail(l) << "'" << id->name << "' is not assignable (sweep variable or domain-typed binding)";
            return;
        }
        mlir::Value rhs = coerce(l, evalValue(node->rvalue), memTy.getElementType());
        if (!rhs) return;
        builder.create<mlir::memref::StoreOp>(l, rhs, slot);
    }

    void visit(ExprStmtNode* node) override { (void)eval(node->expr); }

    void visit(SweepStmtNode* node) override {
        mlir::Location l = locOf(node);

        llvm::SmallVector<mlir::Value, 4> operands;
        llvm::SmallVector<mlir::Type, 4> argTypes;
        auto addAxis = [&](SweepAxis* axis) -> bool {
            if (!axis || !axis->collection) {
                fail(l) << "malformed sweep axis";
                return false;
            }
            mlir::Location cl = locOf(axis->collection);
            mlir::Value coll = evalValue(axis->collection);
            if (!coll) return false;
            mlir::Type elem = sweepElementType(axis->collection->semantic_type, cl);
            if (!elem) return false;
            operands.push_back(coll);
            argTypes.push_back(elem);
            return true;
        };
        for (auto* axis : node->iteration_axes)
            if (!addAxis(axis)) return;
        if (node->temporal_axis && !addAxis(node->temporal_axis)) return;

        llvm::SmallVector<mlir::NamedAttribute, 5> attrs;
        attrs.push_back(builder.getNamedAttr(
            "n_axes", builder.getI64IntegerAttr(static_cast<int64_t>(node->iteration_axes.size()))));
        if (node->temporal_axis) attrs.push_back(builder.getNamedAttr("has_time", builder.getUnitAttr()));
        if (node->parallel_safe) attrs.push_back(builder.getNamedAttr("parallel_safe", builder.getUnitAttr()));
        if (node->has_reduction) attrs.push_back(builder.getNamedAttr("has_reduction", builder.getUnitAttr()));
        if (node->has_print) attrs.push_back(builder.getNamedAttr("has_print", builder.getUnitAttr()));

        mlir::Operation* sweep = emit(opname::Sweep, l, {}, operands, attrs, /*regions=*/1);
        {
            mlir::OpBuilder::InsertionGuard guard(builder);
            mlir::Block* block = builder.createBlock(&sweep->getRegion(0));
            llvm::ScopedHashTableScope<llvm::StringRef, mlir::Value> scope(symbolTable);

            size_t i = 0;
            for (auto* axis : node->iteration_axes)
                symbolTable.insert(axis->var_name, block->addArgument(argTypes[i++], l));
            if (node->temporal_axis)
                symbolTable.insert(node->temporal_axis->var_name, block->addArgument(argTypes[i], l));

            if (node->body) node->body->accept(this);

            builder.setInsertionPointToEnd(block);
            emit(opname::Yield, l, {}, {});
        }
    }

    void visit(WhenStmtNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Value cond = evalValue(node->condition);
        if (!cond) return;
        if (!cond.getType().isInteger(1)) {
            fail(l) << "'when' condition must be Boolean";
            return;
        }
        auto ifOp = builder.create<mlir::scf::IfOp>(l, cond, false);
        {
            mlir::OpBuilder::InsertionGuard guard(builder);
            if (ifOp.thenBlock()->mightHaveTerminator())
                builder.setInsertionPoint(ifOp.thenBlock()->getTerminator());
            else
                builder.setInsertionPointToEnd(ifOp.thenBlock());

            if (node->body) node->body->accept(this);
        }
    }

    void visit(LiteralNode* node) override {
        mlir::Location l = locOf(node);
        const std::string& t = node->literal_type;

        if (t == "Int") {
            int64_t v;
            if (llvm::StringRef(node->value).getAsInteger(10, v)) {
                fail(l) << "invalid integer literal '" << node->value << "'";
                return;
            }
            returnValue = builder.create<mlir::arith::ConstantIntOp>(l, v, 64);
        } else if (t == "Bool" || t == "Boolean") {
            returnValue = builder.create<mlir::arith::ConstantIntOp>(l, node->value == "true" ? 1 : 0, 1);
        } else if (t == "Double") {
            double v;
            if (llvm::StringRef(node->value).getAsDouble(v)) {
                fail(l) << "invalid floating-point literal '" << node->value << "'";
                return;
            }
            returnValue = f64Const(l, v);
        } else if (t == "Distance" || t == "Angle" || t == "Duration") {
            K kind = t == "Distance" ? K::Distance : t == "Angle" ? K::Angle : K::Duration;
            double v;
            if (!parseQuantity(node->value, kind, v)) {
                fail(l) << "invalid " << t << " literal '" << node->value << "' (unknown number or unit)";
                return;
            }
            returnValue = f64Const(l, v);
        } else if (t == "String") {
            returnValue = emit1(opname::ConstString, l, opaque("string"), {},
                                {builder.getNamedAttr("value", builder.getStringAttr(node->value))});
        } else {
            fail(l) << "unsupported literal type '" << t << "'";
        }
    }

    void visit(IdentifierNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Value val = symbolTable.lookup(node->name);
        if (val) {
            returnValue = mlir::isa<mlir::MemRefType>(val.getType())
                              ? builder.create<mlir::memref::LoadOp>(l, val).getResult()
                              : val;
            return;
        }
      
        if (node->name.find("::") != std::string::npos) {
            mlir::Type ty = lowerType(node->semantic_type, l);
            if (!ty) return;
            returnValue = emit1(opname::Symbol, l, ty, {},
                                {builder.getNamedAttr("name", builder.getStringAttr(node->name))});
            return;
        }
        fail(l) << "use of undeclared identifier '" << node->name << "'";
    }

    void visit(UnaryExprNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Value v = evalValue(node->operand);
        if (!v) return;
        mlir::Type ty = v.getType();

        if (node->op == UnOp::Neg) {
            if (mlir::isa<mlir::FloatType>(ty)) {
                returnValue = builder.create<mlir::arith::NegFOp>(l, v);
            } else if (ty.isSignlessInteger() && !ty.isInteger(1)) {
                auto zero = builder.create<mlir::arith::ConstantIntOp>(l, 0, ty.getIntOrFloatBitWidth());
                returnValue = builder.create<mlir::arith::SubIOp>(l, zero, v);
            } else if (isSpatialVectorType(ty)) {
                returnValue = emit1(
                    opname::Call, l, ty, {v},
                    {builder.getNamedAttr("callee", builder.getStringAttr("vec_neg")),
                     builder.getNamedAttr("arg_names", builder.getArrayAttr({builder.getStringAttr("")}))});
            } else {
                fail(l) << "cannot negate a value of type " << ty;
            }
        } else { 
            if (!ty.isInteger(1)) {
                fail(l) << "'!' requires a Boolean operand";
                return;
            }
            auto one = builder.create<mlir::arith::ConstantIntOp>(l, 1, 1);
            returnValue = builder.create<mlir::arith::XOrIOp>(l, v, one);
        }
    }

    void visit(BinaryExprNode* node) override {
        mlir::Location l = locOf(node);

        mlir::Value lhs = evalValue(node->left);
        if (!lhs) return;

        if (node->op == BinOp::And || node->op == BinOp::Or) {
            if (!lhs.getType().isInteger(1)) {
                fail(l) << "logical operators require Boolean operands";
                return;
            }

            auto ifOp = builder.create<mlir::scf::IfOp>(
                l, mlir::TypeRange{builder.getI1Type()}, lhs, true);

            auto buildBranch = [&](mlir::Block* block, bool evaluateRhs,
                                   bool constantValue) -> bool {
                mlir::OpBuilder::InsertionGuard guard(builder);

                // Fix: Check mightHaveTerminator() to avoid dereferencing empty sentinel in Block::getTerminator()
                if (block->mightHaveTerminator())
                    block->getTerminator()->erase();

                builder.setInsertionPointToEnd(block);

                mlir::Value result;
                if (evaluateRhs) {
                    result = evalValue(node->right);
                    if (!result) return false;
                    if (!result.getType().isInteger(1)) {
                        fail(l) << "logical operators require Boolean operands";
                        return false;
                    }
                } else {
                    result = builder.create<mlir::arith::ConstantIntOp>(
                        l, constantValue ? 1 : 0, 1);
                }

                builder.create<mlir::scf::YieldOp>(l, result);
                return true;
            };

            if (node->op == BinOp::And) {
                if (!buildBranch(ifOp.thenBlock(), true, false)) return;
                if (!buildBranch(ifOp.elseBlock(), false, false)) return;
            } else {
                if (!buildBranch(ifOp.thenBlock(), false, true)) return;
                if (!buildBranch(ifOp.elseBlock(), true, false)) return;
            }

            returnValue = ifOp.getResult(0);
            return;
        }

        mlir::Value rhs = evalValue(node->right);
        if (!rhs) return;

        // Support SpatialVector binary operations (+, -, *, /, ==, !=)
        const bool lhsVec = isSpatialVectorType(lhs.getType());
        const bool rhsVec = isSpatialVectorType(rhs.getType());
        if (lhsVec || rhsVec) {
            auto emptyNames = builder.getArrayAttr({builder.getStringAttr(""), builder.getStringAttr("")});
            if (lhsVec && rhsVec && lhs.getType() == rhs.getType()) {
                if (node->op == BinOp::Add || node->op == BinOp::Sub) {
                    llvm::StringRef callee = node->op == BinOp::Add ? "vec_add" : "vec_sub";
                    returnValue = emit1(opname::Call, l, lhs.getType(), {lhs, rhs},
                                        {builder.getNamedAttr("callee", builder.getStringAttr(callee)),
                                         builder.getNamedAttr("arg_names", emptyNames)});
                    return;
                }
                if (node->op == BinOp::Eq || node->op == BinOp::Neq) {
                    llvm::StringRef callee = node->op == BinOp::Eq ? "vec_eq" : "vec_neq";
                    returnValue = emit1(opname::Call, l, builder.getI1Type(), {lhs, rhs},
                                        {builder.getNamedAttr("callee", builder.getStringAttr(callee)),
                                         builder.getNamedAttr("arg_names", emptyNames)});
                    return;
                }
            }
            if (node->op == BinOp::Mul && lhsVec != rhsVec) {
                mlir::Value vec = lhsVec ? lhs : rhs;
                mlir::Value scale = coerce(l, lhsVec ? rhs : lhs, builder.getF64Type());
                if (!scale) return;
                returnValue = emit1(opname::Call, l, vec.getType(), {vec, scale},
                                    {builder.getNamedAttr("callee", builder.getStringAttr("vec_scale")),
                                     builder.getNamedAttr("arg_names", emptyNames)});
                return;
            }
            if (node->op == BinOp::Div && lhsVec && !rhsVec) {
                mlir::Value scale = coerce(l, rhs, builder.getF64Type());
                if (!scale) return;
                returnValue = emit1(opname::Call, l, lhs.getType(), {lhs, scale},
                                    {builder.getNamedAttr("callee", builder.getStringAttr("vec_div")),
                                     builder.getNamedAttr("arg_names", emptyNames)});
                return;
            }
            fail(l) << "unsupported vector binary operator";
            return;
        }

        if (mlir::isa<mlir::OpaqueType>(lhs.getType()) && lhs.getType() == rhs.getType() &&
            (node->op == BinOp::Eq || node->op == BinOp::Neq)) {
            auto emptyNames = builder.getArrayAttr({builder.getStringAttr(""), builder.getStringAttr("")});
            llvm::StringRef callee = node->op == BinOp::Eq ? "domain_eq" : "domain_neq";
            returnValue = emit1(opname::Call, l, builder.getI1Type(), {lhs, rhs},
                                {builder.getNamedAttr("callee", builder.getStringAttr(callee)),
                                 builder.getNamedAttr("arg_names", emptyNames)});
            return;
        }

        if (!unify(l, lhs, rhs)) return;

        mlir::Type ty = lhs.getType();
        const bool isFloat = mlir::isa<mlir::FloatType>(ty);
        if (!isFloat && !mlir::isa<mlir::IntegerType>(ty)) {
            fail(l) << "operator is not defined for values of type " << ty;
            return;
        }

        using FP = mlir::arith::CmpFPredicate;
        using IP = mlir::arith::CmpIPredicate;
        auto arith = [&](auto fTag, auto iTag) -> mlir::Value {
            using FOp = decltype(fTag);
            using IOp = decltype(iTag);
            return isFloat ? builder.create<FOp>(l, lhs, rhs).getResult()
                           : builder.create<IOp>(l, lhs, rhs).getResult();
        };
        auto cmp = [&](FP fp, IP ip) -> mlir::Value {
            return isFloat ? builder.create<mlir::arith::CmpFOp>(l, fp, lhs, rhs).getResult()
                           : builder.create<mlir::arith::CmpIOp>(l, ip, lhs, rhs).getResult();
        };

        switch (node->op) {
            case BinOp::Add: returnValue = arith(mlir::arith::AddFOp{}, mlir::arith::AddIOp{}); break;
            case BinOp::Sub: returnValue = arith(mlir::arith::SubFOp{}, mlir::arith::SubIOp{}); break;
            case BinOp::Mul: returnValue = arith(mlir::arith::MulFOp{}, mlir::arith::MulIOp{}); break;
            case BinOp::Div: returnValue = arith(mlir::arith::DivFOp{}, mlir::arith::DivSIOp{}); break;
            case BinOp::Mod: returnValue = arith(mlir::arith::RemFOp{}, mlir::arith::RemSIOp{}); break;
            case BinOp::Lt: returnValue = cmp(FP::OLT, IP::slt); break;
            case BinOp::Le: returnValue = cmp(FP::OLE, IP::sle); break;
            case BinOp::Gt: returnValue = cmp(FP::OGT, IP::sgt); break;
            case BinOp::Ge: returnValue = cmp(FP::OGE, IP::sge); break;
            case BinOp::Eq: returnValue = cmp(FP::OEQ, IP::eq); break;
            case BinOp::Neq: returnValue = cmp(FP::UNE, IP::ne); break;
            default: break;
        }
    }

    void visit(ArrayLiteralNode* node) override {
        mlir::Location l = locOf(node);
        const semantic::Type* st = node->semantic_type;
        if (!st || st->kind != K::Array) {
            fail(l) << "array literal has no Array semantic type";
            return;
        }
        mlir::Type elemTy = lowerType(st->elem_type, l);
        mlir::Type arrTy = lowerType(st, l);
        if (!elemTy || !arrTy) return;

        llvm::SmallVector<mlir::Value, 8> elems;
        for (auto* e : node->elements) {
            mlir::Value v = coerce(l, evalValue(e), elemTy);
            if (!v) return;
            elems.push_back(v);
        }
        returnValue = emit1(opname::MakeArray, l, arrTy, elems);
    }

    void visit(ArrayIndexNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Value arr = evalValue(node->array_obj);
        mlir::Value idx = coerce(l, evalValue(node->index), builder.getI64Type());
        mlir::Type ty = lowerType(node->semantic_type, l);

        if (!arr || !idx || !ty) return;

        llvm::SmallVector<mlir::NamedAttribute, 1> attrs;
        if (node->no_bounds_check) {
            attrs.push_back(
                builder.getNamedAttr("no_bounds_check", builder.getUnitAttr()));
        }

        returnValue = emit1(opname::Index, l, ty, {arr, idx}, attrs);
    }

    void visit(AttributeAccessNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Value obj = evalValue(node->object);
        mlir::Type ty = lowerType(node->semantic_type, l);
        if (!obj || !ty) return;
        returnValue = emit1(opname::GetField, l, ty, {obj},
                            {builder.getNamedAttr("field", builder.getStringAttr(node->field))});
    }

    void visit(MethodCallNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Value obj = evalValue(node->object);
        if (!obj) return;

        llvm::SmallVector<mlir::Value, 4> args;
        llvm::SmallVector<mlir::Attribute, 4> names;
        if (!lowerArgs(l, node->args, args, names)) return;

        llvm::SmallVector<mlir::Type, 1> results;
        if (!resultTypes(node->semantic_type, l, results)) return;

        // 1. Static GroundStation/Target position() (0 arguments) -> vyoma.station_position
        if (node->method_name == "position" && args.empty()) {
            if (results.size() != 1) return;
            returnValue = emit1(opname::StationPosition, l, results[0], {obj});
            return;
        }

        // 2. Satellite.position(Epoch) -> vyoma.sat_position
        if (node->method_name == "position" && args.size() == 1) {
            mlir::Value t = coerce(l, args[0], builder.getF64Type());
            if (!t || results.size() != 1) return;
            returnValue = emit1(opname::SatPosition, l, results[0], {obj, t});
            return;
        }

        // 3. Coordinate Transformation: pos.in_frame(Frame::ECEF, epoch) -> frame_matrix + rotate
        if (node->method_name == "in_frame" && results.size() == 1) {
            mlir::Value epochVal;
            if (args.size() >= 2) {
                epochVal = coerce(l, args.back(), builder.getF64Type());
            }
            if (epochVal) {
                mlir::Type matTy = opaque("matrix");
                mlir::Value mat = emit1(opname::FrameMatrix, l, matTy, {epochVal});
                returnValue = emit1(opname::Rotate, l, results[0], {mat, obj});
                return;
            }
        }

        // 4. Elevation: 1 argument (sat_ecef, station) or 2 arguments (sat_pos, station, epoch)
        if (node->method_name == "elevation") {
            if (results.size() != 1) return;
            if (args.size() == 1) {
                returnValue = emit1(opname::Elevation, l, results[0], {obj, args[0]});
                return;
            }
            if (args.size() == 2) {
                mlir::Value epoch = coerce(l, args[1], builder.getF64Type());
                if (!epoch) return;
                returnValue = emit1(opname::Elevation, l, results[0], {obj, args[0], epoch});
                return;
            }
        }

        llvm::SmallVector<mlir::Value, 5> operands{obj};
        operands.append(args.begin(), args.end());
        mlir::Operation* op = emit(
            opname::Call, l, results, operands,
            {builder.getNamedAttr("callee", builder.getStringAttr(node->method_name)),
             builder.getNamedAttr("method", builder.getUnitAttr()),
             builder.getNamedAttr("arg_names", builder.getArrayAttr(names))});
        returnValue = results.empty() ? mlir::Value() : op->getResult(0);
    }

    void visit(FunctionCallNode* node) override {
        mlir::Location l = locOf(node);
        auto* callee = findIdentifier(node->function);
        if (!callee) {
            fail(l) << "only direct calls by name are supported";
            return;
        }
        llvm::SmallVector<mlir::Value, 4> args;
        llvm::SmallVector<mlir::Attribute, 4> names;
        if (!lowerArgs(l, node->args, args, names)) return;

        llvm::SmallVector<mlir::Type, 1> results;
        if (!resultTypes(node->semantic_type, l, results)) return;

        llvm::SmallVector<mlir::NamedAttribute, 3> attrs{
            builder.getNamedAttr("callee", builder.getStringAttr(callee->name)),
            builder.getNamedAttr("arg_names", builder.getArrayAttr(names))
        };

        if (node->orbit_eccentricity_class >= 0) {
            attrs.push_back(builder.getNamedAttr(
                "ecc_class",
                builder.getI64IntegerAttr(node->orbit_eccentricity_class)));
        }

        mlir::Operation* op = emit(opname::Call, l, results, args, attrs);
        returnValue = results.empty() ? mlir::Value() : op->getResult(0);
    }

    void visit(TypeConstructorNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Type ty = lowerTypeNode(node->construct_type, l);
        llvm::SmallVector<mlir::Value, 4> args;
        llvm::SmallVector<mlir::Attribute, 4> names;
        if (!ty || !lowerArgs(l, node->args, args, names)) return;
        llvm::SmallVector<mlir::NamedAttribute, 2> attrs{
            builder.getNamedAttr("arg_names", builder.getArrayAttr(names))};
        if (node->orbit_eccentricity_class >= 0) {
            attrs.push_back(builder.getNamedAttr(
                "ecc_class", builder.getI64IntegerAttr(node->orbit_eccentricity_class)));
        }
        returnValue = emit1(opname::Construct, l, ty, args, attrs);
    }

    void visit(StructInitNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Type ty = lowerTypeNode(node->struct_type, l);
        if (!ty) return;
        llvm::SmallVector<mlir::Value, 4> vals;
        llvm::SmallVector<mlir::Attribute, 4> names;
        for (auto* f : node->fields) {
            if (!f || !f->value) {
                fail(l) << "malformed field initialiser";
                return;
            }
            mlir::Value v = evalValue(f->value);
            if (!v) return;
            vals.push_back(v);
            names.push_back(builder.getStringAttr(f->name));
        }
        returnValue = emit1(opname::Construct, l, ty, vals,
                            {builder.getNamedAttr("arg_names", builder.getArrayAttr(names))});
    }

    void visit(TimeGridNode* node) override {
        mlir::Location l = locOf(node);
        mlir::Type f64 = builder.getF64Type();
        mlir::Value s = coerce(l, evalValue(node->start_epoch), f64);
        mlir::Value e = coerce(l, evalValue(node->end_epoch), f64);
        mlir::Value d = coerce(l, evalValue(node->step_duration), f64);
        if (!s || !e || !d) return;
        returnValue = emit1(opname::TimeGrid, l, opaque("timegrid"), {s, e, d});
    }

    void visit(TypeNode*) override {}
    void visit(Argument*) override {}
    void visit(FieldInit*) override {}
    void visit(SweepAxis*) override {}

private:
    mlir::InFlightDiagnostic fail(mlir::Location l) {
        hadError = true;
        return mlir::emitError(l);
    }

    mlir::Location locOf(const ASTNode* n) {
        return mlir::FileLineColLoc::get(&context, sourceName, n->line, n->col);
    }

    template <typename NodeT>
    mlir::Value eval(NodeT* n) {
        returnValue = nullptr;
        n->accept(this);
        mlir::Value v = returnValue;
        returnValue = nullptr;
        return v;
    }

    template <typename NodeT>
    mlir::Value evalValue(NodeT* n) {
        mlir::Value v = eval(n);
        if (!v && !hadError) fail(locOf(n)) << "expression does not produce a value";
        return v;
    }

    mlir::Operation* emit(llvm::StringRef name, mlir::Location l, llvm::ArrayRef<mlir::Type> results,
                          llvm::ArrayRef<mlir::Value> operands,
                          llvm::ArrayRef<mlir::NamedAttribute> attrs = {}, unsigned regions = 0) {
        mlir::OperationState state(l, name);
        state.addTypes(results);
        state.addOperands(operands);
        state.addAttributes(attrs);
        for (unsigned i = 0; i < regions; ++i) state.addRegion();
        return builder.create(state);
    }

    mlir::Value emit1(llvm::StringRef name, mlir::Location l, mlir::Type result,
                      llvm::ArrayRef<mlir::Value> operands,
                      llvm::ArrayRef<mlir::NamedAttribute> attrs = {}) {
        return emit(name, l, {result}, operands, attrs)->getResult(0);
    }

    mlir::Type opaque(const std::string& name) {
        return mlir::OpaqueType::get(builder.getStringAttr("vyoma"), name);
    }

    mlir::Value f64Const(mlir::Location l, double v) {
        return builder.create<mlir::arith::ConstantFloatOp>(l, builder.getF64Type(), llvm::APFloat(v));
    }

    mlir::Value createSlot(mlir::Location l, mlir::Type elemTy) {
        mlir::OpBuilder::InsertionGuard guard(builder);
        builder.setInsertionPointToStart(entryBlock);
        return builder.create<mlir::memref::AllocaOp>(l, mlir::MemRefType::get({}, elemTy));
    }

    mlir::Type lowerScalarOrOpaque(K kind, const std::string& mnemonic, mlir::Location l) {
        switch (kind) {
            case K::Int: return builder.getI64Type();
            case K::Boolean: return builder.getI1Type();
            case K::Double:
            case K::Distance:
            case K::Angle:
            case K::Duration:
            case K::Epoch: return builder.getF64Type();  // canonical units: m, rad, s
            case K::Error:
            case K::Void:
                fail(l) << "type has no value representation";
                return nullptr;
            default:
                if (mnemonic == "unknown") {
                    fail(l) << "cannot lower an unknown or malformed type";
                    return nullptr;
                }
                return opaque(mnemonic);
        }
    }

    mlir::Type lowerType(const semantic::Type* t, mlir::Location l) {
        if (!t) {
            fail(l) << "expression has no semantic type (did the semantic pass run?)";
            return nullptr;
        }
        return lowerScalarOrOpaque(t->kind, mnemonicOf(t), l);
    }

    mlir::Type lowerTypeNode(const TypeNode* t, mlir::Location l) {
        K kind;
        if (!t || !kindFromName(t->type_name, kind)) {
            fail(l) << "unknown type '" << (t ? t->type_name : "<null>") << "'";
            return nullptr;
        }
        return lowerScalarOrOpaque(kind, mnemonicOf(t), l);
    }
  
    mlir::Type sweepElementType(const semantic::Type* t, mlir::Location l) {
        if (!t) {
            fail(l) << "sweep collection has no semantic type (did the semantic pass run?)";
            return nullptr;
        }
        switch (t->kind) {
            case K::Array: return lowerType(t->elem_type, l);
            case K::Constellation: return opaque("satellite");
            case K::GroundNetwork: return opaque("ground_asset");  // see TypeContext::is_assignable
            case K::TimeGrid: return builder.getF64Type();         // Epoch
            default:
                fail(l) << "cannot sweep over a value of type " << t->to_string();
                return nullptr;
        }
    }

    bool resultTypes(const semantic::Type* t, mlir::Location l, llvm::SmallVectorImpl<mlir::Type>& out) {
        if (!t) {
            fail(l) << "call has no semantic type (did the semantic pass run?)";
            return false;
        }
        if (t->kind == K::Void) return true;
        mlir::Type ty = lowerType(t, l);
        if (!ty) return false;
        out.push_back(ty);
        return true;
    }

    bool lowerArgs(mlir::Location l, const std::vector<Argument*>& args,
                   llvm::SmallVectorImpl<mlir::Value>& vals,
                   llvm::SmallVectorImpl<mlir::Attribute>& names) {
        for (auto* a : args) {
            if (!a || !a->value) {
                fail(l) << "malformed argument";
                return false;
            }
            mlir::Value v = evalValue(a->value);
            if (!v) return false;
            vals.push_back(v);
            names.push_back(builder.getStringAttr(a->name));
        }
        return true;
    }

    mlir::Value coerce(mlir::Location l, mlir::Value v, mlir::Type target) {
        if (!v) return nullptr;
        mlir::Type src = v.getType();
        if (src == target) return v;

        if (mlir::isa<mlir::FloatType>(target) && src.isSignlessInteger() && !src.isInteger(1))
            return builder.create<mlir::arith::SIToFPOp>(l, target, v);

        if (mlir::isa<mlir::OpaqueType>(src) && mlir::isa<mlir::OpaqueType>(target))
            return emit1(opname::Cast, l, target, {v});

        fail(l) << "cannot implicitly convert " << src << " to " << target;
        return nullptr;
    }

    bool unify(mlir::Location l, mlir::Value& a, mlir::Value& b) {
        if (a.getType() == b.getType()) return true;
        const bool fa = mlir::isa<mlir::FloatType>(a.getType());
        const bool fb = mlir::isa<mlir::FloatType>(b.getType());
        mlir::Type common = fa ? a.getType() : fb ? b.getType() : builder.getI64Type();
        a = coerce(l, a, common);
        b = coerce(l, b, common);
        return a && b;
    }

    mlir::MLIRContext& context;
    mlir::OpBuilder builder;
    std::string sourceName;
    mlir::OwningOpRef<mlir::ModuleOp> module;
    mlir::Block* entryBlock = nullptr;
    llvm::ScopedHashTable<llvm::StringRef, mlir::Value> symbolTable;
    mlir::Value returnValue;
    bool hadError = false;
};

bool isOpNamed(mlir::Value v, llvm::StringRef name) {
    mlir::Operation* d = v.getDefiningOp();
    return d && d->getName().getStringRef() == name;
}

// ===========================================================================
// Optimization 1: Elevation Strength Reduction (Whitepaper §4.3 & Plan O4)
// Replaces asin + sqrt with quadratic dot-product comparison.
// ===========================================================================
struct ElevationStrengthReduction : public mlir::OpRewritePattern<mlir::arith::CmpFOp> {
    using OpRewritePattern<mlir::arith::CmpFOp>::OpRewritePattern;

    mlir::LogicalResult matchAndRewrite(mlir::arith::CmpFOp cmp,
                                        mlir::PatternRewriter& rewriter) const override {
        switch (cmp.getPredicate()) {
            case mlir::arith::CmpFPredicate::OGT:
            case mlir::arith::CmpFPredicate::OGE:
            case mlir::arith::CmpFPredicate::OLT:
            case mlir::arith::CmpFPredicate::OLE:
                break;
            default:
                return mlir::failure();
        }

        const bool lhsIsEl = isOpNamed(cmp.getLhs(), opname::Elevation);
        const bool rhsIsEl = isOpNamed(cmp.getRhs(), opname::Elevation);
        if (lhsIsEl == rhsIsEl) return mlir::failure();

        mlir::Operation* elev = (lhsIsEl ? cmp.getLhs() : cmp.getRhs()).getDefiningOp();
        mlir::Value mask = lhsIsEl ? cmp.getRhs() : cmp.getLhs();
        if (elev->getNumResults() != 1 ||
            (elev->getNumOperands() != 2 && elev->getNumOperands() != 3))
            return mlir::failure();

        mlir::FloatAttr maskAttr;
        if (!mlir::matchPattern(mask, mlir::m_Constant(&maskAttr))) return mlir::failure();
        const double m = maskAttr.getValueAsDouble();
        if (!(std::abs(m) <= llvm::numbers::pi / 2.0)) return mlir::failure();

        mlir::Location loc = cmp.getLoc();
        mlir::OperationState state(loc, opname::SinElevation);
        state.addOperands(elev->getOperands());
        state.addTypes(elev->getResultTypes());
        mlir::Value sinEl = rewriter.create(state)->getResult(0);

        mlir::Value sinMask = rewriter.create<mlir::arith::ConstantOp>(
            loc, rewriter.getFloatAttr(mask.getType(), std::sin(m)));

        rewriter.replaceOpWithNewOp<mlir::arith::CmpFOp>(
            cmp, cmp.getPredicate(), lhsIsEl ? sinEl : sinMask, lhsIsEl ? sinMask : sinEl);

        if (elev->use_empty()) rewriter.eraseOp(elev);
        return mlir::success();
    }
};

// ===========================================================================
// Optimization 2: Orbit Position Split (Whitepaper §4.6 & Plan O3)
// Splits sat_position into orbit_prep(sat) and orbit_eval(prep, epoch)
// ===========================================================================
struct OrbitPositionSplit : public mlir::OpRewritePattern<mlir::Operation> {
    OrbitPositionSplit(mlir::MLIRContext* context)
        : OpRewritePattern<mlir::Operation>(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(mlir::Operation* op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (op->getName().getStringRef() != opname::SatPosition)
            return mlir::failure();
        if (op->getNumOperands() != 2 || op->getNumResults() != 1)
            return mlir::failure();

        mlir::Location loc = op->getLoc();
        mlir::Value sat = op->getOperand(0);
        mlir::Value epoch = op->getOperand(1);

        // 1. Create vyoma.orbit_prep(%sat)
        mlir::Type prepTy = mlir::OpaqueType::get(
            rewriter.getStringAttr("vyoma"), "orbit_prep");
        mlir::OperationState prepState(loc, opname::OrbitPrep);
        prepState.addOperands({sat});
        prepState.addTypes({prepTy});
        mlir::Value prep = rewriter.create(prepState)->getResult(0);

        // 2. Create vyoma.orbit_eval(%prep, %epoch)
        mlir::OperationState evalState(loc, opname::OrbitEval);
        evalState.addOperands({prep, epoch});
        evalState.addTypes(op->getResultTypes());
        mlir::Value pos = rewriter.create(evalState)->getResult(0);

        rewriter.replaceOp(op, pos);
        return mlir::success();
    }
};

// ===========================================================================
// Optimization 3: Sweep Invariant Hoisting (Whitepaper §4.1, §4.2 & Plan O1)
// Hoists pure loop-invariant domain computations out of vyoma.sweep regions.
// ===========================================================================
struct SweepInvariantHoisting : public mlir::OpRewritePattern<mlir::Operation> {
    SweepInvariantHoisting(mlir::MLIRContext* context)
        : OpRewritePattern<mlir::Operation>(context, /*benefit=*/1) {}

    mlir::LogicalResult matchAndRewrite(mlir::Operation* op,
                                        mlir::PatternRewriter& rewriter) const override {
        if (op->getName().getStringRef() != opname::Sweep)
            return mlir::failure();
        if (op->getNumRegions() != 1 || op->getRegion(0).empty())
            return mlir::failure();

        mlir::Block& body = op->getRegion(0).front();
        bool changed = false;

        for (auto it = body.begin(); it != body.end();) {
            mlir::Operation& innerOp = *it++;
            if (innerOp.getName().getStringRef() == opname::Yield)
                continue;

            llvm::StringRef name = innerOp.getName().getStringRef();
            bool isPureDomainOp = (name == opname::OrbitPrep ||
                                   name == opname::StationPosition ||
                                   name == opname::ConstString ||
                                   name == opname::Symbol ||
                                   name == opname::FrameMatrix);

            if (!isPureDomainOp && !mlir::isMemoryEffectFree(&innerOp))
                continue;

            bool allOperandsOutside = true;
            for (mlir::Value operand : innerOp.getOperands()) {
                if (!op->isProperAncestor(operand.getParentRegion()->getParentOp())) {
                    continue;
                }
                allOperandsOutside = false;
                break;
            }

            if (allOperandsOutside) {
                rewriter.moveOpBefore(&innerOp, op);
                changed = true;
            }
        }

        return changed ? mlir::success() : mlir::failure();
    }
};

}  // namespace

void prepareContext(mlir::MLIRContext& ctx) {
    ctx.loadDialect<mlir::arith::ArithDialect, mlir::func::FuncDialect,
                    mlir::memref::MemRefDialect, mlir::scf::SCFDialect,
                    vyoma::dialect::VyomaDialect>();
    ctx.allowUnregisteredDialects();
}

mlir::OwningOpRef<mlir::ModuleOp> generate(mlir::MLIRContext& ctx, ProgramNode* root,
                                           llvm::StringRef sourceName) {
    prepareContext(ctx);
    Generator gen(ctx, sourceName);
    return gen.run(root);
}

void registerDomainOptimizations(mlir::RewritePatternSet& patterns) {
    patterns.add<ElevationStrengthReduction>(patterns.getContext());
    patterns.add<OrbitPositionSplit>(patterns.getContext());
    patterns.add<SweepInvariantHoisting>(patterns.getContext());
}

mlir::LogicalResult runDomainOptimizations(mlir::ModuleOp module) {
    mlir::RewritePatternSet patterns(module.getContext());
    registerDomainOptimizations(patterns);
    return mlir::applyPatternsGreedily(module, std::move(patterns));
}

}  // namespace mlirgen
}  // namespace vyoma