#ifndef VEKTOR_SEMCHECK_H
#define VEKTOR_SEMCHECK_H

#include "ast.h"

// run semantic checks on a parsed program; return 0 on success, non-zero on error
int semcheck_program(const ASTNode *root);

#endif
