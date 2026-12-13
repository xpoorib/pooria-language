#include "vm.h"

/* Mark-and-sweep collector.
 *
 * Roots:
 *   - the operand stack [0, vm->top)
 *   - all module objects (their global tables)
 *   - the pending error value (vm->error_val when vm->has_error)
 *
 * Invariant for native code: any Value not reachable from those roots must
 * not be live across an allocation (the VM keeps operands on the stack, so
 * this is automatic for bytecode execution).
 */

void gc_mark_obj(VM *vm, Obj *o) {
  while (o) {
    if (o->marked) return;
    o->marked = 1;
    switch (o->kind) {
      case OBJ_LIST: {
        List *l = (List *)o;
        for (int i = 0; i < l->len; i++) gc_mark_value(vm, l->items[i]);
        break;
      }
      case OBJ_MAP: {
        Map *m = (Map *)o;
        for (int i = 0; i < m->cap; i++)
          if (m->state[i] == 1) {
            gc_mark_value(vm, m->keys[i]);
            gc_mark_value(vm, m->vals[i]);
          }
        break;
      }
      case OBJ_REC: {
        Rec *r = (Rec *)o;
        int nf = vm->im->records[r->rec_idx].nfields;
        for (int i = 0; i < nf; i++) gc_mark_value(vm, r->fields[i]);
        break;
      }
      case OBJ_CLOSURE: {
        Closure *c = (Closure *)o;
        gc_mark_obj(vm, (Obj *)c->mod);
        for (int i = 0; i < c->ncells; i++) gc_mark_value(vm, c->cells[i]);
        break;
      }
      case OBJ_CELL:
        gc_mark_value(vm, ((Cell *)o)->v);
        break;
      case OBJ_MODULE: {
        ModuleObj *m = (ModuleObj *)o;
        gc_mark_obj(vm, (Obj *)m->name);
        int total = POR_N_PRELUDE + vm->im->modules[m->idx].n_globals;
        for (int i = 0; i < total && i < m->globals_cap; i++)
          gc_mark_value(vm, m->globals[i]);
        break;
      }
      case OBJ_ERROR: {
        ErrObj *e = (ErrObj *)o;
        gc_mark_value(vm, e->message);
        gc_mark_value(vm, e->kind);
        break;
      }
      case OBJ_ITER:
        gc_mark_value(vm, ((Iter *)o)->target);
        break;
      case OBJ_STR: case OBJ_NATIVE:
        break;
    }
    o = o->next;
  }
}

void gc_mark_value(VM *vm, Value v) {
  if (v.tag == VAL_OBJ && v.o) gc_mark_obj(vm, v.o);
}

static void mark_roots(VM *vm) {
  for (int i = 0; i < vm->top; i++) gc_mark_value(vm, vm->stack[i]);
  for (int i = 0; i < vm->n_mods; i++)
    if (vm->mod_objs[i]) gc_mark_obj(vm, (Obj *)vm->mod_objs[i]);
  if (vm->has_error) gc_mark_value(vm, vm->error_val);
}

void gc_collect(VM *vm) {
  mark_roots(vm);

  Obj **link = &vm->objects;
  Obj *o = vm->objects;
  while (o) {
    if (o->marked) {
      o->marked = 0;
      link = &o->next;
      o = o->next;
    } else {
      Obj *dead = o;
      o = o->next;
      *link = o;
      switch (dead->kind) {
        case OBJ_LIST: free(((List *)dead)->items); break;
        case OBJ_MAP: {
          Map *m = (Map *)dead;
          free(m->keys); free(m->vals); free(m->state);
          break;
        }
        case OBJ_REC: free(((Rec *)dead)->fields); break;
        case OBJ_CLOSURE: free(((Closure *)dead)->cells); break;
        case OBJ_MODULE: free(((ModuleObj *)dead)->globals); break;
        default: break;
      }
      vm->bytes_alloc -= sizeof(Obj) + 64; /* approximate accounting */
      free(dead);
    }
  }
  vm->next_gc = vm->bytes_alloc * 2;
  if (vm->next_gc < 1024 * 1024) vm->next_gc = 1024 * 1024;
}
