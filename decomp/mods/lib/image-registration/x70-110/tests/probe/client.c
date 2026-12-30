#include "x70mod.h"
#include "x70_image_registration.h"
#include "x70_registration_stack.h"
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_stack_align(const struct x70_registration_stack_request *r,
    struct x70_registration_stack_report *out) { return x70_registration_stack_align(r,out); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_stack_drain(struct x70_registration_stack_report *r)
{ return x70_registration_stack_drain(r); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_stack_wait(void *context) { return context ? -110 : 0; }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_detect(const struct x70_registration_detect_request *r,
    struct x70_registration_detect_packet *p) { return x70_registration_prepare_detection(r, p); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_match(const struct x70_registration_match_request *r,
    struct x70_registration_match_packet *p) { return x70_registration_prepare_matching(r, p); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_start_detection(const struct x70_registration_detect_request *r)
{ return x70_registration_start_detection(r); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_start_matching(const struct x70_registration_match_request *r)
{ return x70_registration_start_matching(r); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_poll(unsigned int generation) { return x70_registration_poll(generation); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_cancel(unsigned int generation) { return x70_registration_cancel(generation); }
__attribute__((section(".text.x70mod_runtime")))
void stock_registration_report(struct x70_registration_report *report) { x70_registration_report(report); }

__attribute__((section(".text.x70mod_runtime")))
int stock_registration_fit(const struct x70_registration_affine_request *r,
    struct x70_registration_affine_result *out) { return x70_registration_fit_affine(r,out); }
__attribute__((section(".text.x70mod_runtime")))
void stock_registration_options(struct x70_registration_affine_options *out)
{ x70_registration_affine_stock_options(out); }

__attribute__((section(".text.x70mod_runtime")))
int stock_registration_compact(const struct x70_registration_buffer *raw,
    const struct x70_registration_buffer *compact,unsigned int count,unsigned int shift)
{ return x70_registration_compact_points(raw,compact,count,shift); }

__attribute__((section(".text.x70mod_runtime")))
int stock_registration_retouch(const struct x70_registration_affine_result *fit,int *words)
{ return x70_registration_affine_to_retouch(fit,words); }

__attribute__((section(".text.x70mod_runtime")))
int stock_registration_pyramid(const struct x70_registration_pyramid_request *r,
    struct x70_registration_pyramid_layout *out)
{ return x70_registration_prepare_pyramid_layout(r,out); }

__attribute__((section(".text.x70mod_runtime")))
int stock_registration_native_detect(const struct x70_registration_native_detect_request *r,
    struct x70_registration_detect_packet *out)
{ return x70_registration_prepare_native_detection(r,out); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_native_match(const struct x70_registration_native_match_request *r,
    struct x70_registration_match_packet *out)
{ return x70_registration_prepare_native_matching(r,out); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_start_native_detection(const struct x70_registration_native_detect_request *r)
{ return x70_registration_start_native_detection(r); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_start_native_matching(const struct x70_registration_native_match_request *r)
{ return x70_registration_start_native_matching(r); }

__attribute__((section(".text.x70mod_runtime")))
int stock_registration_reduction(const struct x70_registration_reduction_request *r,
    struct x70_registration_reduction_packet *out)
{ return x70_registration_prepare_reduction(r,out); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_start_reduction(const struct x70_registration_reduction_request *r)
{ return x70_registration_start_reduction(r); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_poll_reduction(unsigned int generation)
{ return x70_registration_poll_reduction(generation); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_cancel_reduction(unsigned int generation)
{ return x70_registration_cancel_reduction(generation); }
__attribute__((section(".text.x70mod_runtime")))
void stock_registration_report_reduction(struct x70_registration_report *out)
{ x70_registration_report_reduction(out); }

__attribute__((section(".text.x70mod_runtime")))
int stock_registration_start_pyramid(const struct x70_registration_pyramid_generation *r)
{ return x70_registration_start_pyramid(r); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_poll_pyramid(unsigned int generation)
{ return x70_registration_poll_pyramid(generation); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_cancel_pyramid(unsigned int generation)
{ return x70_registration_cancel_pyramid(generation); }
__attribute__((section(".text.x70mod_runtime")))
void stock_registration_report_pyramid(struct x70_registration_report *out)
{ x70_registration_report_pyramid(out); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_warp(const struct x70_registration_warp_request *r,struct x70_registration_warp_packet *p)
{ return x70_registration_prepare_warp(r,p); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_start_warp(const struct x70_registration_warp_request *r)
{ return x70_registration_start_warp(r); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_poll_warp(unsigned int generation)
{ return x70_registration_poll_warp(generation); }
__attribute__((section(".text.x70mod_runtime")))
int stock_registration_cancel_warp(unsigned int generation)
{ return x70_registration_cancel_warp(generation); }
__attribute__((section(".text.x70mod_runtime")))
void stock_registration_report_warp(struct x70_registration_report *r)
{ x70_registration_report_warp(r); }
