#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <ctype.h>
#include <string.h>
#include <assert.h>

#define TFOBJ_TYPE_INT 0
#define TFOBJ_TYPE_STR 1
#define TFOBJ_TYPE_BOOL 2
#define TFOBJ_TYPE_LIST 3
#define TFOBJ_TYPE_SYMBOL 4

// It is possible to have the same .c that change its functionallity depending on the argv

/*
        struct {
            struct tfobj **ele;     //pointer to list of pointers of objects
            size_t len;
            size_t alloc_len;       // Memorize the effective allocation w.r.t. to len. Power of two in increase, fixed in decrease
        } list;

    The choice of having a simple list and not a linked list is O(1) efficient if I use alloc_len
    alloc_len with a power of two dimension. 
    In this way with the use of realloc I copy the data present and alloc more space for next
    The copy is expensive but is not frequent.
    ADV:
    1. Guaranteed Locality
    2. Search of element in position x is O(1) and not O(N) like a Linked List
            Even a for cycle is a problem!
*/


/* =========================== Data Structures ======================================= */

typedef struct tfobj {       //use typedef in order to call it without rewriting the word struct everytime
    int refcount;
    int type;                       // TFOBJ_TYPE_*
    union {
        int i;
        struct {
            char *ptr;
            size_t len;
        } str;
        int b;
        struct {
            struct tfobj **ele;     //pointer to list of pointers of objects
            size_t len;
            int quoted;                // true or false
            // size_t alloc_len;       // Ricordando l'effettiva allocazione rispetto la lunghezza: 4 da vuota, realloc() poi: copiando gli elementi
        } list;
    };
} tfobj;

typedef struct tfparser {
    char *prg;     // the (start of the) program to compile into a list
    char *p;       // next token to parse
} tfparser;


/* =========================== Functions Prototypes ============================*/
void retain(tfobj *o);
void release(tfobj *o);



/* =========================== Allocation Wrappers ======================================= */

// xmalloc is a version of malloc that goes crazy if mem is finished
void *xmalloc(size_t size) {
    void *ptr = malloc(size);
    if (ptr == NULL) {
        fprintf(stderr, "Out of memory allocating: %zu bytes", size);
        exit(1);
    }
    return ptr;
}

void *xrealloc(void *base_ptr, size_t size) {
    void *ptr = realloc(base_ptr, size);
    if (ptr == NULL) {
        fprintf(stderr, "Out of memory allocating: %zu bytes", size);
        exit(1);
    }
    return ptr;
}


/* =========================== Object related Functions ======================================= 
*  The following functions allocate Toy Forth objects of every type
*
*/

/* Allocate and initialize a new Toy Forth object, without a type specification */
tfobj *createObject(int type) {
    tfobj *o = malloc(sizeof(tfobj));
    o->type = type;
    o->refcount = 1;
    return o;
}

tfobj *createIntObject(int i) {
    tfobj *o = createObject(TFOBJ_TYPE_INT);
    o->i = i;
    return o;
}

tfobj *createBoolObject(int i) {
    tfobj *o = createObject(TFOBJ_TYPE_BOOL);
    o->i = i;
    return o;
}

/* free(o) is not sufficient for STRING and LIST because their attributes have other pointers! */
void freeObject(tfobj *o) {
    switch(o->type) 
    {
    case TFOBJ_TYPE_LIST:
        for (size_t j = 0; j < o->list.len; j++) {
            tfobj *ele = o->list.ele[j];
            freeObject(ele);
        }
        break;
    case TFOBJ_TYPE_SYMBOL || TFOBJ_TYPE_STR:
        free(o->str.ptr);
        printf("%s", o->str.ptr);
        break;
    default:
        break;
    }
    free(o);
}

void retain(tfobj *o) {
    o->refcount++;
}

void release(tfobj *o) {
    assert(o->refcount > 0);
    o->refcount--;
    if(o->refcount == 0){
        freeObject(o);
    }
}


/* ============================== String object ======================================= */
tfobj *createStringObject(char *s, size_t len) {
    tfobj *o = createObject(TFOBJ_TYPE_STR);   
    o->str.ptr = xmalloc(len+1);
    o->str.len = len;
    memcpy(o->str.ptr, s, len);
    // terminator
    o->str.ptr[len] = 0;
    return o;
}

tfobj *createSymbolObject(char *s, size_t len) {
    tfobj *o = createStringObject(s, len);
    o->type = TFOBJ_TYPE_SYMBOL;
    return o;
}


// ATTENTION ATTENTION ATTENTION
// ATTENTION ATTENTION ATTENTION
// ATTENTION ATTENTION ATTENTION
// ATTENTION ATTENTION ATTENTION
// ATTENTION ATTENTION ATTENTION
// ATTENTION ATTENTION ATTENTION
// ATTENTION ATTENTION ATTENTION
// ATTENTION ATTENTION ATTENTION
// Why are we not using the strcmp? 
// 0 if same, 1 if a>b, -1 if a<b
int compareStringObject(tfobj *a, tfobj *b) {
    size_t minlen = a->str.len < b->str.len ? a->str.len : b->str.len;
    int cmp = memcmp(a->str.ptr, b->str.ptr, minlen);
    if (cmp == 0) {
        if (a->str.len == b->str.len) return 0;
        else if (a->str.len > b->str.len) return 1;
        else return -1;
    }
    else {
        if (cmp < 0) return -1;
        else return 1;
    }
}


/* ============================== List object ======================================= */

// at the start is empty
tfobj *createListObject(void){
    tfobj *o = createObject(TFOBJ_TYPE_LIST);
    o->list.ele = NULL;
    o->list.len = 0;
    return o;
}

/* Add the new element at the end of the list
 * It is up to the caller to increment the reference count
*/
void listPush(tfobj *l, tfobj *ele) {
    l->list.ele = xrealloc(l->list.ele, sizeof(tfobj*) * (l->list.len+1));
    l->list.ele[l->list.len] = ele;
    l->list.len++;
}



/* ================= Translate program.tf in ToyForth list ======================================= */

// remember parser.p[0] = deferencing = *parser.p
void parseSpaces(tfparser *parser){
    while(isspace(parser->p[0])) {
        parser->p++;
    }
}


#define MAX_NUM_LEN 128

tfobj *parseNumber(tfparser *parser){
    char buf[MAX_NUM_LEN];
    char *start = parser->p;
    char *end;
    int is_valid = 1;
    if (parser->p[0] == '-') parser->p++;
    while(parser->p[0] && !(isspace(parser->p[0]))) {
        if (!isdigit(parser->p[0])) {
            is_valid = 0;
        }
        parser->p++;
    }
    end = parser->p;
    int numlen = end - start;
    if (numlen >= MAX_NUM_LEN) return NULL;

    if (!is_valid || (numlen == 1 && start[0] == '-')) return NULL;

    memcpy(buf, start, numlen);
    buf[numlen] = 0;

    tfobj *o = createIntObject(atoi(buf));

    return o;
}

// Return true or false
int is_symbol_char(int c) {
    char symchars[] = "+-*/%";
    if (isalpha(c)) 
        return 1;
    else if ((strchr(symchars, c) != NULL))
        return 1;
    else 
        return 0;
    //return isalpha(c) || (strchr(symchars, c) != NULL);
}

tfobj *parseSymbol(tfparser *parser){
    char *start = parser->p;
    char *end;
    char symchars[] = "+-*/%";
    while(parser->p[0] && is_symbol_char(parser->p[0]))
        parser->p++;
    end = parser->p;
    int numlen = end-start;
    return createSymbolObject(start,numlen);
}


/* */
tfobj *compile(char *prg){
    // tfparser *parser = xmalloc(sizeof(tfparser)); WRONG I use the Stack, not the Heap
    tfparser parser; 
    parser.prg = prg;
    parser.p = prg;
    tfobj *parsed_list = createListObject();


    while(parser.p) {
        tfobj *o;
        char *token_start = parser.p;

        parseSpaces(&parser);
        if (parser.p[0] == 0) break;                    // End of program
        //  ERROR   if (isdigit(parser.p[0]) || parser.p[0] == '-') the '-' is only at the start of a number
        if (isdigit(parser.p[0]) || (parser.p[0] == '-' && isdigit(parser.p[1])) ) {
            o = parseNumber(&parser);
        } 
        else if (is_symbol_char(parser.p[0])) {
            o = parseSymbol(&parser);
        }
        else {
            o = NULL;
        }

        // Check if the current token produced a parsing error
        if (o == NULL) {
            printf("Syntax error near: %32s ...\n", token_start);
        } else {
            listPush(parsed_list, o);
        }
    }
    return parsed_list;
}


/* ============================ Print Object ======================================= */
void printObject(tfobj *o) {
    switch(o->type) 
    {
    case TFOBJ_TYPE_INT:
        printf("%d", o->i);
        break;
    case TFOBJ_TYPE_LIST:
        printf("[ ");
        for (size_t j = 0; j < o->list.len; j++) {
            tfobj *ele = o->list.ele[j];
            print_object(ele);
            if( j != o->list.len-1)
                printf(" ");
        }
        printf("]");
        break;
    case TFOBJ_TYPE_SYMBOL:
        printf("%s", o->str.ptr);
        break;
    default:
        printf("?");
    }
}


/* ========================== Basic Standard Library ======================================= */


/* Verify */
void basicMathFunctions(tfctx *ctx, tfobj *name) {
    if (ctxCheckStackMinLen(ctx,2) == 1 ) return;
    // Last in
    tfobj *b = ctxStackPop(ctx, 1, TFOBJ_TYPE_INT);
    tfobj *a = ctxStackPop(ctx, 0, TFOBJ_TYPE_INT);
    if (a == NULL | b == NULL) return;
    switch (name->str.ptr[0])
    {
    case '+':
        int result = a->i + b->i;        
        break;
    case '-':
        int result = a->i - b->i;        
        break;
    case '*':
        int result = a->i * b->i;        
        break;
    case '/':
        int result = a->i - b->i;        
        break;
    default:
        break;
    }
    ctxStackPush(ctx, createIntObject(result));
}



/* ========================== Execution and context ======================================= */

tffuncentry *getFunctionByName(tfctx *ctx, tfobj *name) {
    for (size_t j = 0; j < ctx->functable.func_count; j++) {
        tffuncentry *fe = ctx->functable.func_table[j];
        if (compareStringObject(fe->name, name) == 0)
            return fe; 
    }
    return NULL;
}

/* Push a new function entry in the context.
 * It is up to the caller to set: C callback or list representing user defined functions */
tffuncentry *registerFunction(tfctx *ctx, tfobj *name) {
    ctx->functable.func_table = xrealloc(ctx->functable.func_table, 
                                         sizeof(tffuncentry*) * (ctx->functable.func_count+1));
    tffuncentry *fe = xmalloc(sizeof(tffuncentry));
    ctx->functable.func_count++;
    fe->name = name;
    retain(name);
    fe->callback = NULL;
    fe->user_func = NULL;
    return fe;
}



/* Register a new function with a given name in the function table of the context.
 * The function can't fail. If a function with the same exist, it is override*/
void registerCFunction(tfctx *ctx, char name, void (*callback) (tfctx *ctx, tfobj *name)){
    tffuncentry *fe;                                            //fe = function entry
    tfobj *oname = createStringObject(name, strlen(name));
    fe = getFunctionByName(ctx, oname);
    if (fe) {
        if (fe->user_func) {
            release(fe->user_func);
            fe->user_func = NULL;
        }
        fe->callback = callback;
    } else {
        fe = registerFunction(ctx, oname);
        fe->callback = callback;
    }
    release(oname);
}


// The context is the stack and it is a ListObject 
tfctx *createContext(){
    tfctx *ctx = xmalloc(sizeof(tfctx));
    ctx->stack = createListObject();
    ctx->functable.func_table = NULL;
    ctx->functable.func_count = 0;
    registerCFunction(ctx, "+", basicMathFunctions);
    return ctx;
}

// magic trick in order to compile.
// By default C it would assign an integer to the typedef tfctx!!!
struct tfctx;

/* Function table entry: each of this entry represents a symbol name 
 * associated with a function implementation. */
typedef struct FunctionTableEntry {
    tfobj *name;
    void (*callback) (struct tfctx *ctx, tfobj *name);
    tfobj *user_func;
} tffuncentry;


struct FunctionTable {
    tffuncentry **func_table;
    size_t func_count;
}; 

/* Here the context ctx is the stack*/
typedef struct tfctx {
    tfobj *stack;
    struct FunctionTable functable;
} tfctx;



/* Try to resolve and call the Function associated with the symbol name 'word'
 * Return 0 if it is good
 * Return 1 otherwise */
int callSymbol(tfctx *ctx, tfobj *word) {
    tffuncentry *fe = getFunctionByName(ctx,word);
    if (pe == NULL) return  1;
    return 0;
}

/* Execute Toy Forth program stored into the list 'prg' */
void exec(tfctx *ctx, tfobj *prg){
    assert(prg->type == TFOBJ_TYPE_LIST);
    for(size_t j = 0; j < prg->list.len; j++) {
        tfobj *word = prg->list.ele[j];
        switch (word->type) 
        {
        case TFOBJ_TYPE_SYMBOL:
            callSymbol(ctx, word);
            break;
        
        default:
            listPush(ctx->stack, word);
            Retain(word);
            break;
        }
    }
}

/* ================================== Main ======================================= */


int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "ERROR: it missing the file. Usage: %s <filename>\n", argv[0]); // stderr is the output 
        return 1;
    } 

    /* Read the program in memory, for later parsing */
    FILE *fp = fopen(argv[1], "r");
    if (fp == NULL) {
        perror("Opening ToyForth without a file");
        return 1;
    }
    fseek(fp, 0, SEEK_END);
    long file_size = ftell(fp);
    printf("Source file size %ld\n", file_size);
    char *prgtext = xmalloc(file_size+1);
    fseek(fp, 0, SEEK_SET);
    fread(prgtext, file_size, 1, fp);
    prgtext[file_size] = 0;                         // Null term
    
    fclose(fp);

    printf("Program text: \"%s\"\n", prgtext);

    tfobj *prg = compile(prgtext);
    printObject(prg);
    printf("\n");

    tfctx *ctx = createContext();
    exec(ctx,prg);

    printf("Stack content at end: ");
    printObject(ctx->stack);
    printf("\n");

    return 0;
}