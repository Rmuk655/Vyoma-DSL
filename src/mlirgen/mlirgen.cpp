// MLIR generation: walks the checked AST and emits a module with one function,
// vyoma_main. Scalars become arith/memref ops (reassignable locals get a stack
// slot), domain values and operations become vyoma dialect ops. Also builds
// the domain optimization pipeline used by the driver.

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
#include "passes/Passes.h"
#include "mlir/Pass/PassManager.h"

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
inline constexpr llvm::StringLiteral StationUpVector("vyoma.station_up_vector");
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
inline constexpr llvm::StringLiteral SetField("vyoma.set_field");
inline constexpr llvm::StringLiteral SetIndex("vyoma.set_index");
inline constexpr llvm::StringLiteral HasLos("vyoma.has_los");
inline constexpr llvm::StringLiteral Distance("vyoma.distance");
inline constexpr llvm::StringLiteral Tabulate("vyoma.tabulate");
inline constexpr llvm::StringLiteral Lookup("vyoma.lookup");
inline constexpr llvm::StringLiteral Print("vyoma.print");
}  // namespace opname

// Name of a domain TypeKind as used in vyoma type mnemonics.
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

// Vyoma dialect type text for a semantic type.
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

// Same, for a type written in the source (a TypeNode).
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

// Convert a unit literal such as "500.0km" to SI base units (m, rad, s).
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

// The find* helpers return the node if it has that class, else nullptr.
IdentifierNode* findIdentifier(ASTNode* node) {
    if (!node) return nullptr;
    IdentifierProbe probe;
    node->accept(&probe);
    return probe.result;
}

class ArrayIndexProbe final : public ASTVisitor {
public:
    ArrayIndexNode* result = nullptr;

    void visit(ArrayIndexNode* node) override { result = node; }
    void visit(ProgramNode*) override {}
    void visit(BlockNode*) override {}
    void visit(VarDeclNode*) override {}
    void visit(AssignNode*) override {}
    void visit(ExprStmtNode*) override {}
    void visit(SweepStmtNode*) override {}
    void visit(WhenStmtNode*) override {}
    void visit(LiteralNode*) override {}
    void visit(IdentifierNode*) override {}
    void visit(BinaryExprNode*) override {}
    void visit(UnaryExprNode*) override {}
    void visit(ArrayLiteralNode*) override {}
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

ArrayIndexNode* findArrayIndex(ASTNode* node) {
    if (!node) return nullptr;
    ArrayIndexProbe probe;
    node->accept(&probe);
    return probe.result;
}

class AttributeAccessProbe final : public ASTVisitor {
public:
    AttributeAccessNode* result = nullptr;

    void visit(AttributeAccessNode* node) override { result = node; }
    void visit(ProgramNode*) override {}
    void visit(BlockNode*) override {}
    void visit(VarDeclNode*) override {}
    void visit(AssignNode*) override {}
    void visit(ExprStmtNode*) override {}
    void visit(SweepStmtNode*) override {}
    void visit(WhenStmtNode*) override {}
    void visit(LiteralNode*) override {}
    void visit(IdentifierNode*) override {}
    void visit(BinaryExprNode*) override {}
    void visit(UnaryExprNode*) override {}
    void visit(ArrayLiteralNode*) override {}
    void visit(ArrayIndexNode*) override {}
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

AttributeAccessNode* findAttributeAccess(ASTNode* node) {
    if (!node) return nullptr;
    AttributeAccessProbe probe;
    node->accept(&probe);
    return probe.result;
}

// The AST visitor that builds the module. Each expression visit leaves its
// result in returnValue; eval() reads it.
class Generator : public ASTVisitor {
public:
    Generator(mlir::MLIRContext& ctx, llvm::StringRef source)
        : context(ctx), builder(&ctx), sourceName(source.str()) {
        module = mlir::OwningOpRef<mlir::ModuleOp>(mlir::ModuleOp::create(builder.getUnknownLoc()));
    }

    // Returns null if generation reported an error or the module fails to verify.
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

    // Value to store for `cur op= rhs` (plain `=` gives rhs).
    mlir::Value computeAssignedValue(mlir::Location l, AssignOp op, mlir::Value cur, mlir::Value rhs) {
        // The parser already expands `x += e` to `x = x + e` but keeps the AssignOp tag.
        // Returning `rhs` directly prevents mlirgen from double-applying the operator.
        return rhs;
    }

    void visit(AssignNode* node) override {
        mlir::Location l = locOf(node);

        // 1. Array element assignment: arr[idx] = rhs
        if (auto* idxNode = findArrayIndex(node->lvalue)) {
            mlir::Value arr = evalValue(idxNode->array_obj);
            mlir::Value idx = coerce(l, evalValue(idxNode->index), builder.getI64Type());
            if (!arr || !idx) return;
            mlir::Type elemTy = lowerType(node->lvalue->semantic_type, l);
            if (!elemTy) return;
            mlir::Value rhs = coerce(l, evalValue(node->rvalue), elemTy);
            if (!rhs) return;
            mlir::Value finalVal = rhs;
            if (node->op != AssignOp::Set) {
                mlir::Value cur = emit1(opname::Index, l, elemTy, {arr, idx});
                finalVal = computeAssignedValue(l, node->op, cur, rhs);
            }
            llvm::SmallVector<mlir::NamedAttribute, 1> attrs;
            if (idxNode->no_bounds_check) {
                attrs.push_back(builder.getNamedAttr("no_bounds_check", builder.getUnitAttr()));
            }
            emit(opname::SetIndex, l, {}, {arr, idx, finalVal}, attrs);
            return;
        }

        // 2. Field assignment: obj.field = rhs
        if (auto* attrNode = findAttributeAccess(node->lvalue)) {
            mlir::Value obj = evalValue(attrNode->object);
            if (!obj) return;
            mlir::Type fieldTy = lowerType(node->lvalue->semantic_type, l);
            if (!fieldTy) return;
            mlir::Value rhs = coerce(l, evalValue(node->rvalue), fieldTy);
            if (!rhs) return;
            mlir::Value finalVal = rhs;
            llvm::SmallVector<mlir::NamedAttribute, 1> fieldAttrs = {
                builder.getNamedAttr("field", builder.getStringAttr(attrNode->field))};
            if (node->op != AssignOp::Set) {
                mlir::Value cur = emit1(opname::GetField, l, fieldTy, {obj}, fieldAttrs);
                finalVal = computeAssignedValue(l, node->op, cur, rhs);
            }
            emit(opname::SetField, l, {}, {obj, finalVal}, fieldAttrs);
            return;
        }

        // 3. Plain variable assignment
        auto* id = findIdentifier(node->lvalue);
        if (!id) {
            fail(l) << "unsupported lvalue in assignment";
            return;
        }
        mlir::Value slot = symbolTable.lookup(id->name);
        if (!slot) {
            fail(l) << "assignment to undeclared variable '" << id->name << "'";
            return;
        }
        auto memTy = mlir::dyn_cast<mlir::MemRefType>(slot.getType());
        if (memTy) {
            mlir::Value rhs = coerce(l, evalValue(node->rvalue), memTy.getElementType());
            if (!rhs) return;
            mlir::Value finalVal = rhs;
            if (node->op != AssignOp::Set) {
                mlir::Value cur = builder.create<mlir::memref::LoadOp>(l, slot);
                finalVal = computeAssignedValue(l, node->op, cur, rhs);
            }
            builder.create<mlir::memref::StoreOp>(l, finalVal, slot);
            return;
        }

        // Domain-typed or value-bound identifier
        mlir::Value rhs = coerce(l, evalValue(node->rvalue), slot.getType());
        if (!rhs) return;
        mlir::Value finalVal = computeAssignedValue(l, node->op, slot, rhs);
        symbolTable.insert(id->name, finalVal);
    }

    void visit(ExprStmtNode* node) override { (void)eval(node->expr); }

    // vyoma.sweep with the collections (and time grid) as operands and one
    // region argument per axis.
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

    // when (cond) { ... } becomes scf.if without an else branch.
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
                returnValue = checkedIntOp(l, BinOp::Sub, zero, v);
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
            if (!isFloat) {
                // Int division and remainder: a zero divisor is a runtime error
                // (vy_div_zero prints the position and exits). INT64_MIN / -1
                // overflows: a runtime error for /. For % the result is 0, so
                // divide by 1 instead (MIN % 1 = 0) to avoid the hardware trap.
                if (std::is_same_v<IOp, mlir::arith::DivSIOp> || std::is_same_v<IOp, mlir::arith::RemSIOp>) {
                    const unsigned width = rhs.getType().getIntOrFloatBitWidth();
                    mlir::Value zero = builder.create<mlir::arith::ConstantIntOp>(l, 0, width);
                    mlir::Value isZero = builder.create<mlir::arith::CmpIOp>(l, mlir::arith::CmpIPredicate::eq, rhs, zero);
                    auto ifOp = builder.create<mlir::scf::IfOp>(l, isZero, /*withElse=*/false);
                    {
                        mlir::OpBuilder::InsertionGuard guard(builder);
                        builder.setInsertionPointToStart(ifOp.thenBlock());
                        int32_t line = 0, column = 0;
                        if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(l)) {
                            line = static_cast<int32_t>(fileLoc.getLine());
                            column = static_cast<int32_t>(fileLoc.getColumn());
                        }
                        builder.create<mlir::func::CallOp>(l, divZeroFunction(), mlir::ValueRange{
                            builder.create<mlir::arith::ConstantIntOp>(l, line, 32),
                            builder.create<mlir::arith::ConstantIntOp>(l, column, 32)});
                    }
                    mlir::Value minusOne = builder.create<mlir::arith::ConstantIntOp>(l, -1, width);
                    mlir::Value one = builder.create<mlir::arith::ConstantIntOp>(l, 1, width);
                    mlir::Value minValue = builder.create<mlir::arith::ConstantOp>(
                        l, builder.getIntegerAttr(rhs.getType(), llvm::APInt::getSignedMinValue(width)));
                    mlir::Value overflow = builder.create<mlir::arith::AndIOp>(l,
                        builder.create<mlir::arith::CmpIOp>(l, mlir::arith::CmpIPredicate::eq, lhs, minValue),
                        builder.create<mlir::arith::CmpIOp>(l, mlir::arith::CmpIPredicate::eq, rhs, minusOne));
                    if (std::is_same_v<IOp, mlir::arith::DivSIOp>)
                        emitIntOverflowCheck(l, overflow);
                    mlir::Value divisor = builder.create<mlir::arith::SelectOp>(l, overflow, one, rhs);
                    return builder.create<IOp>(l, lhs, divisor).getResult();
                }
            }
            if (!isFloat && !lhs.getType().isInteger(1)) {
                if (std::is_same_v<IOp, mlir::arith::AddIOp>) return checkedIntOp(l, BinOp::Add, lhs, rhs);
                if (std::is_same_v<IOp, mlir::arith::SubIOp>) return checkedIntOp(l, BinOp::Sub, lhs, rhs);
                if (std::is_same_v<IOp, mlir::arith::MulIOp>) return checkedIntOp(l, BinOp::Mul, lhs, rhs);
            }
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
        // Constellation/GroundNetwork label: the variable name (whitepaper 2.4).
        const semantic::Type* collType = node->object->semantic_type;
        if (node->field == "label" && collType &&
            (collType->kind == K::Constellation || collType->kind == K::GroundNetwork)) {
            if (IdentifierNode* id = findIdentifier(node->object)) {
                returnValue = emit1(opname::ConstString, l, opaque("string"), {},
                                    {builder.getNamedAttr("value", builder.getStringAttr(id->name))});
                return;
            }
        }
        mlir::Value obj = evalValue(node->object);
        mlir::Type ty = lowerType(node->semantic_type, l);
        if (!obj || !ty) return;
        // v.frame: the frame is part of the vector's type, so it is a constant.
        const semantic::Type* objType = node->object->semantic_type;
        if (node->field == "frame" && objType && objType->kind == K::SpatialVector &&
            objType->frame != semantic::FrameKind::Unknown) {
            returnValue = emit1(opname::Symbol, l, ty, {},
                                {builder.getNamedAttr("name", builder.getStringAttr(
                                    "Frame::" + semantic::frame_to_string(objType->frame)))});
            return;
        }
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

        const semantic::Type* receiverType = node->object->semantic_type;

        // 1. Satellite.position(Epoch) and GroundStation/Target.position() map to their corresponding position operations.
        if (node->method_name == "position") {
            if (!receiverType || results.size() != 1) return;

            if (receiverType->kind == K::Satellite && args.size() == 1) {
                mlir::Value t = coerce(l, args[0], builder.getF64Type());
                if (!t) return;
                returnValue = emit1(opname::SatPosition, l, results[0], {obj, t});
                return;
            }

            if ((receiverType->kind == K::GroundStation ||
                 receiverType->kind == K::Target ||
                 receiverType->kind == K::GroundAsset) &&
                args.empty()) {
                returnValue = emit1(opname::StationPosition, l, results[0], {obj});
                return;
            }
        }

        // 2. ECI-to-ECEF conversion: emit frame_matrix(epoch) and rotate.
        if (node->method_name == "in_frame" && results.size() == 1) {
            const semantic::Type* resultType = node->semantic_type;
            if (!receiverType || receiverType->kind != K::SpatialVector ||
                !resultType || resultType->kind != K::SpatialVector) {
                fail(l) << "in_frame() requires spatial-vector types";
                return;
            }

            if (receiverType->frame == resultType->frame) {
                returnValue = obj;
                return;
            }

            // Each conversion goes through ECEF: ECI <-> ECEF uses the frame
            // matrix at the Epoch argument (its transpose for ECEF to ECI) and
            // ECEF <-> ENU the GroundStation or Target argument.
            using semantic::FrameKind;
            const FrameKind source = receiverType->frame;
            const FrameKind target = resultType->frame;
            mlir::Value epoch;
            mlir::Value station;
            for (size_t i = 1; i < node->args.size() && i < args.size(); ++i) {
                const auto* argType =
                    node->args[i]->value ? node->args[i]->value->semantic_type : nullptr;
                if (!argType) continue;
                if (argType->kind == K::Epoch && !epoch)
                    epoch = coerce(l, args[i], builder.getF64Type());
                else if ((argType->kind == K::GroundStation || argType->kind == K::Target ||
                          argType->kind == K::GroundAsset) && !station)
                    station = args[i];
            }
            const bool known = [](FrameKind f) {
                return f == FrameKind::ECI || f == FrameKind::ECEF || f == FrameKind::ENU;
            }(source) && (target == FrameKind::ECI || target == FrameKind::ECEF ||
                          target == FrameKind::ENU);
            if (!known) {
                fail(l) << "in_frame() supports only Frame::ECI, Frame::ECEF and Frame::ENU";
                return;
            }
            if ((source == FrameKind::ECI) != (target == FrameKind::ECI) && !epoch) {
                fail(l) << "in_frame() conversion to or from ECI requires an Epoch argument";
                return;
            }
            if ((source == FrameKind::ENU) != (target == FrameKind::ENU) && !station) {
                fail(l) << "in_frame() conversion to or from ENU requires a GroundStation or Target";
                return;
            }
            auto emptyNames = builder.getArrayAttr({builder.getStringAttr(""), builder.getStringAttr("")});
            auto call = [&](llvm::StringRef callee, mlir::Value a, mlir::Value b) {
                return emit1(opname::Call, l, results[0], {a, b},
                             {builder.getNamedAttr("callee", builder.getStringAttr(callee)),
                              builder.getNamedAttr("arg_names", emptyNames)});
            };
            auto frameMatrix = [&]() { return emit1(opname::FrameMatrix, l, opaque("matrix"), {epoch}); };

            // Step 1: to ECEF.
            mlir::Value value = obj;
            if (source == FrameKind::ECI) {
                if (target == FrameKind::ECEF) {
                    returnValue = emit1(opname::Rotate, l, results[0], {frameMatrix(), obj});
                    return;
                }
                // ECI to ENU: the ECEF intermediate has the ECEF vector type.
                value = emit1(opname::Rotate, l,
                              opaque("vector<ecef>"),
                              {frameMatrix(), obj});
                if (!value) return;
            } else if (source == FrameKind::ENU) {
                if (target == FrameKind::ECEF) {
                    returnValue = call("from_enu", obj, station);
                    return;
                }
                value = emit1(opname::Call, l,
                              opaque("vector<ecef>"),
                              {obj, station},
                              {builder.getNamedAttr("callee", builder.getStringAttr("from_enu")),
                               builder.getNamedAttr("arg_names", emptyNames)});
                if (!value) return;
            }
            // Step 2: from ECEF to the target.
            if (target == FrameKind::ENU)
                returnValue = call("to_enu", value, station);
            else if (target == FrameKind::ECI)
                returnValue = call("rotate_transpose", frameMatrix(), value);
            else
                returnValue = value;
            return;
        }

        // 3. Elevation uses the ECEF position and station; its source Epoch argument is not needed by vyoma.elevation.
        if (node->method_name == "elevation") {
            if (args.size() != 2 || results.size() != 1) return;
            returnValue = emit1(opname::Elevation, l, results[0], {obj, args[0]});
            return;
        }

        // 4. Line of sight uses the position, station, and source Epoch.
        if ((node->method_name == "has_line_of_sight" ||
             node->method_name == "has_los") &&
            args.size() == 2) {
            mlir::Value epoch = coerce(l, args[1], builder.getF64Type());
            if (!epoch) return;
            returnValue =
                emit1(opname::HasLos, l, builder.getI1Type(), {obj, args[0], epoch});
            return;
        }

        // 5. SpatialVector distance
        if (node->method_name == "distance" && args.size() == 1) {
            mlir::Type resTy = results.empty() ? builder.getF64Type() : results[0];
            mlir::Value other = args[0];
            const semantic::Type* argType =
                node->args[0]->value ? node->args[0]->value->semantic_type : nullptr;
            if (argType && (argType->kind == K::GroundStation || argType->kind == K::Target ||
                            argType->kind == K::GroundAsset)) {
                // A ground entity stands for its ECEF position.
                other = emit1(opname::StationPosition, l, obj.getType(), {other});
            }
            returnValue = emit1(opname::Distance, l, resTy, {obj, other});
            return;
        }

        // 6. SpatialVector magnitude
        if (node->method_name == "magnitude" && args.empty()) {
            auto emptyNames = builder.getArrayAttr({builder.getStringAttr("")});
            returnValue = emit1(opname::Call, l, builder.getF64Type(), {obj},
                                {builder.getNamedAttr("callee", builder.getStringAttr("vec_mag")),
                                 builder.getNamedAttr("arg_names", emptyNames)});
            return;
        }

        // 7. SpatialVector unit
        if (node->method_name == "unit" && args.empty()) {
            auto emptyNames = builder.getArrayAttr({builder.getStringAttr("")});
            returnValue = emit1(opname::Call, l, obj.getType(), {obj},
                                {builder.getNamedAttr("callee", builder.getStringAttr("vec_unit")),
                                 builder.getNamedAttr("arg_names", emptyNames)});
            return;
        }

        // 8. SpatialVector dot
        if (node->method_name == "dot" && args.size() == 1) {
            auto emptyNames = builder.getArrayAttr({builder.getStringAttr(""), builder.getStringAttr("")});
            returnValue = emit1(opname::Call, l, builder.getF64Type(), {obj, args[0]},
                                {builder.getNamedAttr("callee", builder.getStringAttr("vec_dot")),
                                 builder.getNamedAttr("arg_names", emptyNames)});
            return;
        }

        // 9. SpatialVector cross
        if (node->method_name == "cross" && args.size() == 1) {
            auto emptyNames = builder.getArrayAttr({builder.getStringAttr(""), builder.getStringAttr("")});
            returnValue = emit1(opname::Call, l, obj.getType(), {obj, args[0]},
                                {builder.getNamedAttr("callee", builder.getStringAttr("vec_cross")),
                                 builder.getNamedAttr("arg_names", emptyNames)});
            return;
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

        if (callee->name == "print") {
            for (mlir::Value arg : args) {
                emit(opname::Print, l, {}, {arg},
                     {builder.getNamedAttr("type_name", builder.getStringAttr("val"))});
            }
            returnValue = mlir::Value();
            return;
        }

        // Keplerian takes six Doubles; an Int argument (e: 0) is promoted.
        if (callee->name == "Keplerian") {
            for (mlir::Value& arg : args) {
                if (arg.getType().isSignlessInteger() && !arg.getType().isInteger(1)) {
                    arg = coerce(l, arg, builder.getF64Type());
                    if (!arg) return;
                }
            }
        }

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
            // Domain records have no Int fields; an Int value fills a Double field.
            if (v.getType().isSignlessInteger() && !v.getType().isInteger(1)) {
                v = coerce(l, v, builder.getF64Type());
                if (!v) return;
            }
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

    // Private declaration of the runtime's `void vy_div_zero(i32 line, i32 col)`.
    mlir::func::FuncOp divZeroFunction() {
        if (auto existing = module->lookupSymbol<mlir::func::FuncOp>("vy_div_zero"))
            return existing;
        mlir::OpBuilder::InsertionGuard guard(builder);
        builder.setInsertionPointToStart(module->getBody());
        auto type = builder.getFunctionType({builder.getI32Type(), builder.getI32Type()}, {});
        auto function = builder.create<mlir::func::FuncOp>(builder.getUnknownLoc(), "vy_div_zero", type);
        function.setPrivate();
        return function;
    }

    // Private declaration of the runtime's `void vy_int_overflow_fail(i32 line, i32 col)`.
    mlir::func::FuncOp intOverflowFunction() {
        if (auto existing = module->lookupSymbol<mlir::func::FuncOp>("vy_int_overflow_fail"))
            return existing;
        mlir::OpBuilder::InsertionGuard guard(builder);
        builder.setInsertionPointToStart(module->getBody());
        auto type = builder.getFunctionType({builder.getI32Type(), builder.getI32Type()}, {});
        auto function = builder.create<mlir::func::FuncOp>(builder.getUnknownLoc(), "vy_int_overflow_fail", type);
        function.setPrivate();
        return function;
    }

    // Signed Int overflow is a runtime error: when `overflow` is true, report
    // the source position and exit (vy_int_overflow_fail).
    void emitIntOverflowCheck(mlir::Location l, mlir::Value overflow) {
        auto ifOp = builder.create<mlir::scf::IfOp>(l, overflow, /*withElse=*/false);
        mlir::OpBuilder::InsertionGuard guard(builder);
        builder.setInsertionPointToStart(ifOp.thenBlock());
        int32_t line = 0, column = 0;
        if (auto fileLoc = mlir::dyn_cast<mlir::FileLineColLoc>(l)) {
            line = static_cast<int32_t>(fileLoc.getLine());
            column = static_cast<int32_t>(fileLoc.getColumn());
        }
        builder.create<mlir::func::CallOp>(l, intOverflowFunction(), mlir::ValueRange{
            builder.create<mlir::arith::ConstantIntOp>(l, line, 32),
            builder.create<mlir::arith::ConstantIntOp>(l, column, 32)});
    }

    // a + b, a - b, a * b on Int with the overflow check. The test uses plain
    // arith ops (sign bits of the operands and result; the high half of the
    // 128-bit product for *), which LLVM folds to a flag test.
    mlir::Value checkedIntOp(mlir::Location l, BinOp op, mlir::Value a, mlir::Value b) {
        using IP = mlir::arith::CmpIPredicate;
        const unsigned width = a.getType().getIntOrFloatBitWidth();
        mlir::Value zero = builder.create<mlir::arith::ConstantIntOp>(l, 0, width);
        mlir::Value result, overflow;
        if (op == BinOp::Mul) {
            auto product = builder.create<mlir::arith::MulSIExtendedOp>(l, a, b);
            result = product.getLow();
            mlir::Value shift = builder.create<mlir::arith::ConstantIntOp>(l, width - 1, width);
            mlir::Value sign = builder.create<mlir::arith::ShRSIOp>(l, result, shift);
            overflow = builder.create<mlir::arith::CmpIOp>(l, IP::ne, product.getHigh(), sign);
        } else {
            mlir::Value signs;
            if (op == BinOp::Add) {
                result = builder.create<mlir::arith::AddIOp>(l, a, b);
                // Overflow iff a and b have the same sign and the result's differs.
                signs = builder.create<mlir::arith::AndIOp>(l,
                    builder.create<mlir::arith::XOrIOp>(l, a, result),
                    builder.create<mlir::arith::XOrIOp>(l, b, result));
            } else {
                result = builder.create<mlir::arith::SubIOp>(l, a, b);
                // Overflow iff a and b differ in sign and the result's differs from a's.
                signs = builder.create<mlir::arith::AndIOp>(l,
                    builder.create<mlir::arith::XOrIOp>(l, a, b),
                    builder.create<mlir::arith::XOrIOp>(l, a, result));
            }
            overflow = builder.create<mlir::arith::CmpIOp>(l, IP::slt, signs, zero);
        }
        emitIntOverflowCheck(l, overflow);
        return result;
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
    // Like eval(), but an expression without a value is an error.
    mlir::Value evalValue(NodeT* n) {
        mlir::Value v = eval(n);
        if (!v && !hadError) fail(locOf(n)) << "expression does not produce a value";
        return v;
    }

    // Generic op builder used for vyoma ops by name.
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

    // Stack slot for a mutable local, placed at the top of vyoma_main.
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

    // Type of the region argument for an axis over a value of type t.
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

    // Implicit conversions only: Int to Double, and casts between vyoma types.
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

    // Bring both operands of a binary op to one type (Double if either is).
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
    // Canonical O1-O4 pattern populator bindings
    vyoma::opt::populateOrbitPositionSplitPatterns(patterns);
    vyoma::opt::populateSweepSchedulePatterns(patterns);
    vyoma::opt::populateElevationStrengthReductionPatterns(patterns);
    vyoma::opt::populatePerAxisTabulationPatterns(patterns);
}

// Run the optimization pipeline selected by the driver flags (-O, --parallel,
// --no-domain-opts).
mlir::LogicalResult runDomainOptimizations(mlir::ModuleOp module,
                                           const DriverOptions& driver) {
    mlir::PassManager pm(module.getContext());
    vyoma::opt::PipelineOptions options;
    options.enableDomainOpts = driver.domainOpts;
    options.enableStandardOpts = driver.optLevel >= 2;
    options.enableParallel = driver.parallel;
    options.optLevel = driver.optLevel;
    vyoma::opt::buildVyomaOptimizationPipeline(pm, options);
    if (driver.dumpPasses) {
        pm.printAsTextualPipeline(llvm::errs());
        llvm::errs() << '\n';
    }
    return pm.run(module);
}

}  // namespace mlirgen
}  // namespace vyoma