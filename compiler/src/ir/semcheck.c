#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ast.h"
#include "semcheck.h"

// semantic types tracked by the checker
typedef enum {
    SEM_UNKNOWN = 0,
    SEM_NUM,
    SEM_BOOL,
    SEM_STR,
    SEM_VECTOR,
    SEM_SIMULATION,
    SEM_STAR,
    SEM_PLANET,
    SEM_SATELLITE,
    SEM_RINGS,
    SEM_ORBIT,
    SEM_PARTICLE_GROUP,
    SEM_RANDOM_REGION,
    SEM_CALLABLE,
    SEM_ENTITY_REF,
    SEM_VEC_OR_REGION,
    SEM_ERROR
} SemType;

typedef struct {
    const char *name;
    SemType type;
    int is_builtin;
    int is_callable;
    // for callables: return type and arity (-1 = 0 or 1, -2 = exactly 2)
    SemType return_type;
    int arity;
} SemSymbol;

#define SEM_ENV_CAP 512

typedef struct {
    SemSymbol syms[SEM_ENV_CAP];
    int count;
    int error_count;
} SemEnv;

typedef struct {
    SemType owner;
    const char *name;
    SemType field;
} SemAttr;

// report a semantic error with 1-based line number
static void sem_error(SemEnv *env, int lineno, const char *msg) {
    fprintf(stderr, "[Vektor Semantic Error] Line %d: %s\n", lineno, msg);
    env->error_count += 1;
}

static const char *sem_type_name(SemType type) {
    switch (type) {
        case SEM_UNKNOWN:
            return "unknown";
        case SEM_NUM:
            return "num";
        case SEM_BOOL:
            return "bool";
        case SEM_STR:
            return "str";
        case SEM_VECTOR:
            return "vector";
        case SEM_SIMULATION:
            return "Simulation";
        case SEM_STAR:
            return "Star";
        case SEM_PLANET:
            return "Planet";
        case SEM_SATELLITE:
            return "Satellite";
        case SEM_RINGS:
            return "Rings";
        case SEM_ORBIT:
            return "Orbit";
        case SEM_PARTICLE_GROUP:
            return "ParticleGroup";
        case SEM_RANDOM_REGION:
            return "RandomRegion";
        case SEM_CALLABLE:
            return "callable";
        case SEM_ENTITY_REF:
            return "Planet|Star";
        case SEM_VEC_OR_REGION:
            return "vector|RandomRegion";
        case SEM_ERROR:
            return "error";
    }
    return "unknown";
}

// dsl attribute whitelist with field types (synced with library entities)
static const SemAttr SEM_ATTRS[] = {
    // Simulation
    {SEM_SIMULATION, "name", SEM_STR},
    {SEM_SIMULATION, "duration", SEM_NUM},
    {SEM_SIMULATION, "gravity", SEM_NUM},
    {SEM_SIMULATION, "width", SEM_NUM},
    {SEM_SIMULATION, "height", SEM_NUM},
    {SEM_SIMULATION, "star_count", SEM_NUM},
    {SEM_SIMULATION, "camera_position", SEM_VECTOR},
    {SEM_SIMULATION, "camera_yaw", SEM_NUM},
    {SEM_SIMULATION, "camera_pitch", SEM_NUM},
    {SEM_SIMULATION, "camera_roll", SEM_NUM},

    // PointCloudSphere shared (star / planet / satellite)
    {SEM_STAR, "mass", SEM_NUM},
    {SEM_STAR, "radius", SEM_NUM},
    {SEM_STAR, "position", SEM_VECTOR},
    {SEM_STAR, "velocity", SEM_VECTOR},
    {SEM_STAR, "color", SEM_VECTOR},
    {SEM_STAR, "secondary_color", SEM_VECTOR},
    {SEM_STAR, "color_variation", SEM_NUM},
    {SEM_STAR, "particle_count", SEM_NUM},
    {SEM_STAR, "spin_speed", SEM_NUM},
    {SEM_STAR, "luminosity", SEM_NUM},
    {SEM_STAR, "corona_count", SEM_NUM},
    {SEM_STAR, "turbulence", SEM_NUM},
    {SEM_STAR, "collapse_at", SEM_NUM},
    {SEM_STAR, "go_supernova", SEM_BOOL},
    {SEM_STAR, "burst_count", SEM_NUM},
    {SEM_STAR, "remnant", SEM_STR},
    {SEM_STAR, "phase", SEM_STR},

    {SEM_PLANET, "mass", SEM_NUM},
    {SEM_PLANET, "radius", SEM_NUM},
    {SEM_PLANET, "position", SEM_VECTOR},
    {SEM_PLANET, "velocity", SEM_VECTOR},
    {SEM_PLANET, "color", SEM_VECTOR},
    {SEM_PLANET, "secondary_color", SEM_VECTOR},
    {SEM_PLANET, "color_variation", SEM_NUM},
    {SEM_PLANET, "particle_count", SEM_NUM},
    {SEM_PLANET, "spin_speed", SEM_NUM},
    {SEM_PLANET, "luminosity", SEM_NUM},
    {SEM_PLANET, "polar_caps", SEM_BOOL},
    {SEM_PLANET, "rings", SEM_RINGS},
    {SEM_PLANET, "orbit", SEM_ORBIT},

    {SEM_SATELLITE, "mass", SEM_NUM},
    {SEM_SATELLITE, "radius", SEM_NUM},
    {SEM_SATELLITE, "position", SEM_VECTOR},
    {SEM_SATELLITE, "velocity", SEM_VECTOR},
    {SEM_SATELLITE, "color", SEM_VECTOR},
    {SEM_SATELLITE, "secondary_color", SEM_VECTOR},
    {SEM_SATELLITE, "color_variation", SEM_NUM},
    {SEM_SATELLITE, "particle_count", SEM_NUM},
    {SEM_SATELLITE, "spin_speed", SEM_NUM},
    {SEM_SATELLITE, "luminosity", SEM_NUM},
    {SEM_SATELLITE, "parent", SEM_ENTITY_REF},
    {SEM_SATELLITE, "orbit", SEM_ORBIT},

    {SEM_RINGS, "inner_radius", SEM_NUM},
    {SEM_RINGS, "outer_radius", SEM_NUM},
    {SEM_RINGS, "gap_inner", SEM_NUM},
    {SEM_RINGS, "gap_outer", SEM_NUM},
    {SEM_RINGS, "tilt", SEM_VECTOR},
    {SEM_RINGS, "color", SEM_VECTOR},
    {SEM_RINGS, "secondary_color", SEM_VECTOR},
    {SEM_RINGS, "color_variation", SEM_NUM},
    {SEM_RINGS, "particle_count", SEM_NUM},
    {SEM_RINGS, "position", SEM_VECTOR},
    {SEM_RINGS, "target", SEM_PLANET},
    {SEM_RINGS, "spin_speed", SEM_NUM},

    {SEM_ORBIT, "center", SEM_VECTOR},
    {SEM_ORBIT, "radius", SEM_NUM},
    {SEM_ORBIT, "eccentricity", SEM_NUM},
    {SEM_ORBIT, "inclination", SEM_NUM},
    {SEM_ORBIT, "speed", SEM_NUM},
    {SEM_ORBIT, "color", SEM_VECTOR},
    {SEM_ORBIT, "show_trail", SEM_BOOL},
    {SEM_ORBIT, "angle", SEM_NUM},

    {SEM_PARTICLE_GROUP, "count", SEM_NUM},
    {SEM_PARTICLE_GROUP, "mass", SEM_NUM},
    {SEM_PARTICLE_GROUP, "total_mass", SEM_NUM},
    {SEM_PARTICLE_GROUP, "mode", SEM_STR},
    {SEM_PARTICLE_GROUP, "position", SEM_VEC_OR_REGION},
    {SEM_PARTICLE_GROUP, "center", SEM_VECTOR},
    {SEM_PARTICLE_GROUP, "velocity", SEM_VECTOR},
    {SEM_PARTICLE_GROUP, "color", SEM_VECTOR},
    {SEM_PARTICLE_GROUP, "secondary_color", SEM_VECTOR},
    {SEM_PARTICLE_GROUP, "color_variation", SEM_NUM},
    {SEM_PARTICLE_GROUP, "spread", SEM_NUM},
    {SEM_PARTICLE_GROUP, "inner_radius", SEM_NUM},
    {SEM_PARTICLE_GROUP, "outer_radius", SEM_NUM},
    {SEM_PARTICLE_GROUP, "thickness", SEM_NUM},
    {SEM_PARTICLE_GROUP, "angular_speed", SEM_NUM},

    {SEM_RANDOM_REGION, "low", SEM_VECTOR},
    {SEM_RANDOM_REGION, "high", SEM_VECTOR},
};

static const size_t SEM_ATTR_COUNT = sizeof(SEM_ATTRS) / sizeof(SEM_ATTRS[0]);

static SemSymbol *sem_lookup(SemEnv *env, const char *name) {
    if (name == NULL) {
        return NULL;
    }
    for (int i = 0; i < env->count; i++) {
        if (strcmp(env->syms[i].name, name) == 0) {
            return &env->syms[i];
        }
    }
    return NULL;
}

static int sem_bind(
    SemEnv *env,
    const char *name,
    SemType type,
    int is_builtin,
    int is_callable,
    SemType return_type,
    int arity
) {
    SemSymbol *existing = sem_lookup(env, name);
    if (existing != NULL) {
        existing->type = type;
        existing->is_callable = is_callable;
        existing->return_type = return_type;
        existing->arity = arity;
        return 0;
    }
    if (env->count >= SEM_ENV_CAP) {
        sem_error(env, 0, "symbol table overflow");
        return -1;
    }
    env->syms[env->count].name = name;
    env->syms[env->count].type = type;
    env->syms[env->count].is_builtin = is_builtin;
    env->syms[env->count].is_callable = is_callable;
    env->syms[env->count].return_type = return_type;
    env->syms[env->count].arity = arity;
    env->count += 1;
    return 0;
}

static void sem_seed_builtins(SemEnv *env) {
    sem_bind(env, "sim", SEM_SIMULATION, 1, 0, SEM_UNKNOWN, 0);
    sem_bind(env, "star", SEM_CALLABLE, 1, 1, SEM_STAR, 0);
    sem_bind(env, "planet", SEM_CALLABLE, 1, 1, SEM_PLANET, 0);
    sem_bind(env, "satellite", SEM_CALLABLE, 1, 1, SEM_SATELLITE, 0);
    sem_bind(env, "particle_group", SEM_CALLABLE, 1, 1, SEM_PARTICLE_GROUP, 0);
    sem_bind(env, "rings", SEM_CALLABLE, 1, 1, SEM_RINGS, 0);
    sem_bind(env, "orbit", SEM_CALLABLE, 1, 1, SEM_ORBIT, 0);
    sem_bind(env, "random", SEM_CALLABLE, 1, 1, SEM_UNKNOWN, 2);
    sem_bind(env, "simulate", SEM_CALLABLE, 1, 1, SEM_UNKNOWN, -1);
    sem_bind(env, "Simulation", SEM_CALLABLE, 1, 1, SEM_SIMULATION, 0);
}

static int sem_attr_field(SemType owner, const char *name, SemType *out_field) {
    if (name == NULL) {
        return 0;
    }
    for (size_t i = 0; i < SEM_ATTR_COUNT; i++) {
        if (SEM_ATTRS[i].owner == owner && strcmp(SEM_ATTRS[i].name, name) == 0) {
            if (out_field != NULL) {
                *out_field = SEM_ATTRS[i].field;
            }
            return 1;
        }
    }
    return 0;
}

static int sem_assignable(SemType expected, SemType actual) {
    if (expected == SEM_UNKNOWN || actual == SEM_UNKNOWN) {
        return 1;
    }
    if (actual == SEM_ERROR || expected == SEM_ERROR) {
        return 0;
    }
    if (expected == actual) {
        return 1;
    }
    if (expected == SEM_VEC_OR_REGION && (actual == SEM_VECTOR || actual == SEM_RANDOM_REGION)) {
        return 1;
    }
    if (expected == SEM_ENTITY_REF && (actual == SEM_PLANET || actual == SEM_STAR)) {
        return 1;
    }
    return 0;
}

static int sem_count_args(const ASTNode *args) {
    int n = 0;
    for (const ASTNode *a = args; a != NULL; a = a->next) {
        n += 1;
    }
    return n;
}

static int sem_is_arith_op(ASTOp op) {
    return op == OP_ADD || op == OP_SUB || op == OP_MUL || op == OP_DIV || op == OP_POW;
}

static int sem_is_rel_op(ASTOp op) {
    return op == OP_LT || op == OP_GT || op == OP_LE || op == OP_GE || op == OP_EQ || op == OP_NE;
}

static SemType sem_type_of_expr(SemEnv *env, const ASTNode *node);

static SemType sem_type_of_lvalue(SemEnv *env, const ASTNode *node) {
    if (node == NULL) {
        return SEM_ERROR;
    }
    switch (node->type) {
        case NODE_ID: {
            SemSymbol *sym = sem_lookup(env, node->data.literal.str_val);
            if (sym == NULL) {
                return SEM_UNKNOWN;
            }
            return sym->type;
        }
        case NODE_ATTR: {
            SemType obj = sem_type_of_expr(env, node->data.attr.object);
            if (obj == SEM_UNKNOWN || obj == SEM_ERROR) {
                return obj;
            }
            SemType field = SEM_UNKNOWN;
            if (!sem_attr_field(obj, node->data.attr.attr_name, &field)) {
                char buf[192];
                snprintf(
                    buf,
                    sizeof(buf),
                    "unknown attribute '%s' on type '%s'",
                    node->data.attr.attr_name != NULL ? node->data.attr.attr_name : "",
                    sem_type_name(obj)
                );
                sem_error(env, node->lineno, buf);
                return SEM_ERROR;
            }
            return field;
        }
        case NODE_INDEX: {
            SemType base = sem_type_of_expr(env, node->data.index.target);
            SemType idx = sem_type_of_expr(env, node->data.index.index);
            if (idx != SEM_UNKNOWN && idx != SEM_NUM && idx != SEM_ERROR) {
                sem_error(env, node->lineno, "index expression must be numeric");
            }
            if (base != SEM_UNKNOWN && base != SEM_VECTOR && base != SEM_RANDOM_REGION
                && base != SEM_VEC_OR_REGION && base != SEM_ERROR) {
                char buf[160];
                snprintf(
                    buf,
                    sizeof(buf),
                    "cannot index type '%s' (expected vector or RandomRegion)",
                    sem_type_name(base)
                );
                sem_error(env, node->lineno, buf);
            }
            return SEM_NUM;
        }
        default:
            return SEM_ERROR;
    }
}

static SemType sem_type_of_expr(SemEnv *env, const ASTNode *node) {
    if (node == NULL) {
        return SEM_ERROR;
    }
    switch (node->type) {
        case NODE_NUM:
            return SEM_NUM;
        case NODE_STR:
            return SEM_STR;
        case NODE_BOOL:
            return SEM_BOOL;
        case NODE_PAREN:
            return sem_type_of_expr(env, node->data.paren.expr);
        case NODE_UNOP:
            (void)sem_type_of_expr(env, node->data.unop.operand);
            return SEM_NUM;
        case NODE_BINOP: {
            SemType left = sem_type_of_expr(env, node->data.binop.left);
            SemType right = sem_type_of_expr(env, node->data.binop.right);
            if (sem_is_rel_op(node->data.binop.op)) {
                return SEM_BOOL;
            }
            if (sem_is_arith_op(node->data.binop.op)) {
                if (left != SEM_UNKNOWN && left != SEM_NUM && left != SEM_ERROR) {
                    char buf[160];
                    snprintf(
                        buf,
                        sizeof(buf),
                        "arithmetic operand has type '%s', expected 'num'",
                        sem_type_name(left)
                    );
                    sem_error(env, node->lineno, buf);
                }
                if (right != SEM_UNKNOWN && right != SEM_NUM && right != SEM_ERROR) {
                    char buf[160];
                    snprintf(
                        buf,
                        sizeof(buf),
                        "arithmetic operand has type '%s', expected 'num'",
                        sem_type_name(right)
                    );
                    sem_error(env, node->lineno, buf);
                }
                return SEM_NUM;
            }
            return SEM_UNKNOWN;
        }
        case NODE_VECTOR: {
            for (const ASTNode *el = node->data.vector.elements; el != NULL; el = el->next) {
                SemType t = sem_type_of_expr(env, el);
                if (t != SEM_UNKNOWN && t != SEM_NUM && t != SEM_ERROR) {
                    sem_error(env, node->lineno, "vector elements must be numeric");
                }
            }
            return SEM_VECTOR;
        }
        case NODE_ID: {
            const char *name = node->data.literal.str_val;
            SemSymbol *sym = sem_lookup(env, name);
            if (sym == NULL) {
                char buf[160];
                snprintf(buf, sizeof(buf), "undeclared identifier '%s'", name != NULL ? name : "");
                sem_error(env, node->lineno, buf);
                return SEM_ERROR;
            }
            return sym->type;
        }
        case NODE_ATTR: {
            SemType obj = sem_type_of_expr(env, node->data.attr.object);
            if (obj == SEM_ERROR) {
                return SEM_ERROR;
            }
            if (obj == SEM_UNKNOWN) {
                return SEM_UNKNOWN;
            }
            SemType field = SEM_UNKNOWN;
            if (!sem_attr_field(obj, node->data.attr.attr_name, &field)) {
                char buf[192];
                snprintf(
                    buf,
                    sizeof(buf),
                    "unknown attribute '%s' on type '%s'",
                    node->data.attr.attr_name != NULL ? node->data.attr.attr_name : "",
                    sem_type_name(obj)
                );
                sem_error(env, node->lineno, buf);
                return SEM_ERROR;
            }
            return field;
        }
        case NODE_INDEX: {
            SemType base = sem_type_of_expr(env, node->data.index.target);
            SemType idx = sem_type_of_expr(env, node->data.index.index);
            if (idx != SEM_UNKNOWN && idx != SEM_NUM && idx != SEM_ERROR) {
                sem_error(env, node->lineno, "index expression must be numeric");
            }
            if (base != SEM_UNKNOWN && base != SEM_VECTOR && base != SEM_RANDOM_REGION
                && base != SEM_VEC_OR_REGION && base != SEM_ERROR) {
                char buf[160];
                snprintf(
                    buf,
                    sizeof(buf),
                    "cannot index type '%s' (expected vector or RandomRegion)",
                    sem_type_name(base)
                );
                sem_error(env, node->lineno, buf);
            }
            return SEM_NUM;
        }
        case NODE_CALL: {
            const char *callee = node->data.call.callee;
            SemSymbol *sym = sem_lookup(env, callee);
            if (sym == NULL || !sym->is_callable) {
                char buf[160];
                snprintf(
                    buf,
                    sizeof(buf),
                    "unknown function '%s'",
                    callee != NULL ? callee : ""
                );
                sem_error(env, node->lineno, buf);
                for (const ASTNode *a = node->data.call.args; a != NULL; a = a->next) {
                    (void)sem_type_of_expr(env, a);
                }
                return SEM_ERROR;
            }
            int argc = sem_count_args(node->data.call.args);
            if (sym->arity >= 0 && argc != sym->arity) {
                char buf[160];
                snprintf(
                    buf,
                    sizeof(buf),
                    "function '%s' expects %d argument(s), got %d",
                    callee,
                    sym->arity,
                    argc
                );
                sem_error(env, node->lineno, buf);
            } else if (sym->arity == -1 && argc > 1) {
                char buf[160];
                snprintf(
                    buf,
                    sizeof(buf),
                    "function '%s' expects 0 or 1 argument(s), got %d",
                    callee,
                    argc
                );
                sem_error(env, node->lineno, buf);
            }
            SemType arg0 = SEM_UNKNOWN;
            SemType arg1 = SEM_UNKNOWN;
            int arg_i = 0;
            for (const ASTNode *a = node->data.call.args; a != NULL; a = a->next) {
                SemType at = sem_type_of_expr(env, a);
                if (arg_i == 0) {
                    arg0 = at;
                } else if (arg_i == 1) {
                    arg1 = at;
                }
                arg_i += 1;
            }
            // random overload: two vectors -> RandomRegion, two nums -> Num
            if (callee != NULL && strcmp(callee, "random") == 0 && argc == 2) {
                if (arg0 == SEM_VECTOR && arg1 == SEM_VECTOR) {
                    return SEM_RANDOM_REGION;
                }
                if (arg0 == SEM_NUM && arg1 == SEM_NUM) {
                    return SEM_NUM;
                }
                if (arg0 != SEM_UNKNOWN && arg1 != SEM_UNKNOWN && arg0 != SEM_ERROR
                    && arg1 != SEM_ERROR) {
                    sem_error(
                        env,
                        node->lineno,
                        "random() expects two nums or two vectors"
                    );
                }
                return SEM_UNKNOWN;
            }
            return sym->return_type;
        }
        case NODE_ASSIGN:
        case NODE_EXPR_STMT:
        case NODE_PROGRAM:
            return SEM_ERROR;
    }
    return SEM_UNKNOWN;
}

static void sem_check_stmt(SemEnv *env, const ASTNode *node) {
    if (node == NULL) {
        return;
    }
    if (node->type == NODE_EXPR_STMT) {
        (void)sem_type_of_expr(env, node->data.expr_stmt.expr);
        return;
    }
    if (node->type != NODE_ASSIGN) {
        sem_error(env, node->lineno, "unsupported statement kind");
        return;
    }

    ASTNode *target = node->data.assign.target;
    ASTNode *value = node->data.assign.value;

    // evaluate rhs first so uses are checked before binding
    SemType rhs = sem_type_of_expr(env, value);

    if (target != NULL && target->type == NODE_ID) {
        const char *name = target->data.literal.str_val;
        SemSymbol *sym = sem_lookup(env, name);
        if (sym != NULL && sym->is_builtin) {
            char buf[160];
            snprintf(
                buf,
                sizeof(buf),
                "cannot reassign builtin '%s'",
                name != NULL ? name : ""
            );
            sem_error(env, node->lineno, buf);
            return;
        }
        if (sym != NULL && sym->type != SEM_UNKNOWN && rhs != SEM_UNKNOWN && rhs != SEM_ERROR) {
            if (!sem_assignable(sym->type, rhs) && sym->type != rhs) {
                // allow rebinding user vars to a new concrete type only when previous was unknown;
                // strict: error on incompatible reassignment to same slot
                char buf[192];
                snprintf(
                    buf,
                    sizeof(buf),
                    "cannot assign type '%s' to variable '%s' of type '%s'",
                    sem_type_name(rhs),
                    name != NULL ? name : "",
                    sem_type_name(sym->type)
                );
                sem_error(env, node->lineno, buf);
                return;
            }
        }
        // store a durable copy of the name owned by the ast (lexeme already on heap)
        SemType bind_type = rhs;
        if (bind_type == SEM_ERROR) {
            bind_type = SEM_UNKNOWN;
        }
        if (sym == NULL) {
            if (env->count >= SEM_ENV_CAP) {
                sem_error(env, node->lineno, "symbol table overflow");
                return;
            }
            env->syms[env->count].name = name;
            env->syms[env->count].type = bind_type;
            env->syms[env->count].is_builtin = 0;
            env->syms[env->count].is_callable = 0;
            env->syms[env->count].return_type = SEM_UNKNOWN;
            env->syms[env->count].arity = 0;
            env->count += 1;
        } else {
            sym->type = bind_type;
        }
        return;
    }

    // attribute / index assignment: resolve expected type and check compatibility
    if (target == NULL
        || (target->type != NODE_ATTR && target->type != NODE_INDEX)) {
        sem_error(env, node->lineno, "invalid assignment target");
        return;
    }
    SemType expected = sem_type_of_lvalue(env, target);
    if (expected == SEM_ERROR || expected == SEM_UNKNOWN) {
        return;
    }
    if (rhs != SEM_ERROR && !sem_assignable(expected, rhs)) {
        char buf[192];
        snprintf(
            buf,
            sizeof(buf),
            "type mismatch: cannot assign '%s' to target of type '%s'",
            sem_type_name(rhs),
            sem_type_name(expected)
        );
        sem_error(env, node->lineno, buf);
    }
}

int semcheck_program(const ASTNode *root) {
    if (root == NULL || root->type != NODE_PROGRAM) {
        fprintf(stderr, "[Vektor Semantic Error] Line 0: missing program root\n");
        return 1;
    }

    SemEnv env;
    memset(&env, 0, sizeof(env));
    sem_seed_builtins(&env);

    for (const ASTNode *stmt = root->data.program.statements; stmt != NULL; stmt = stmt->next) {
        sem_check_stmt(&env, stmt);
    }

    return env.error_count == 0 ? 0 : 1;
}
