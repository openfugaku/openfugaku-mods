/* Generated declarations of the stock functions; do not edit. */
#ifndef FM_AARCH64_API_GENERATED_H
#define FM_AARCH64_API_GENERATED_H
#include <stddef.h>
#include <stdint.h>

struct Aapcs64VaList;
struct AfAreaCandidate;
struct AfAreaIndexList;
struct AfAreaListInput;
struct AfAreaListInputHead;
struct AfAreaListOutput;
struct AfAreaListWork;
struct AfAreaSetupArgs;
struct AfAreaSetupInput;
struct AfBufferSet;
struct AfCandidateExportHeader;
struct AfCandidateExportRecord;
struct AfCandidateExportRequest;
struct AfCaptureTimingResult;
struct AfCellKeySelector;
struct AfChaseRequest;
struct AfChaseTarget;
struct AfClassGeometryRecord;
struct AfClassHistoryEntry;
struct AfClassMatchResult;
struct AfClassifierInput;
struct AfClusterInput;
struct AfClusterOutput;
struct AfCropRequest;
struct AfDecoderContext;
struct AfDefocusTable;
struct AfDisplayTiming;
struct AfDriveLensPosition;
struct AfDriveMotionPlan;
struct AfDriveMotionRequest;
struct AfDriveProfile;
struct AfExposureTripleInput;
struct AfExposureTripleOutput;
struct AfFocusMoveProfile;
struct AfFrameBlock;
struct AfFrameConfigHead;
struct AfFrameCountRecord;
struct AfFrameGridInput;
struct AfFrameMapping;
struct AfFrameSlotInfo;
struct AfFrameSlotTable;
struct AfGridDimensions;
struct AfGridLayout;
struct AfGridTuningBlock;
struct AfGroupResult;
struct AfGroupSelection;
struct AfGroupSet;
struct AfGroupSlot;
struct AfHistorySlot;
struct AfImgdcStartBuffer;
struct AfLayout5Input;
struct AfLayout5Record;
struct AfLayoutEntry;
struct AfLayoutRecord;
struct AfLensBlockCopy;
struct AfLensQuery;
struct AfLensWorkFrame;
struct AfPafWindow;
struct AfPhaseFit;
struct AfPhaseFitCfg;
struct AfPhaseFitResult;
struct AfPhasePrepareArgs;
struct AfPhaseProcessArgs;
struct AfPhasePublishSelectBlock;
struct AfPhaseRecord;
struct AfPhaseReliabilityCfg;
struct AfPhaseRequest;
struct AfPhaseRequestTail;
struct AfPhaseSlice;
struct AfPolynomialInfo;
struct AfPreHeader;
struct AfPrepareRequest;
struct AfReadoutArea120c;
struct AfReadoutBuffers;
struct AfReadoutJob;
struct AfReadoutLensPosition;
struct AfRect;
struct AfRectLimits;
struct AfRegionFrameBlock;
struct AfRegionLayout;
struct AfRegionPair;
struct AfRegionRecord;
struct AfRegionRequest;
struct AfRegionSet;
struct AfRelativeRect;
struct AfResultRecord;
struct AfScheduleSlot;
struct AfSelectionCandidate;
struct AfSortKey;
struct AfSourceList;
struct AfStore;
struct AfStoreEntry;
struct AfSubjdcPayload19e6;
struct AfSubjectCandidateList;
struct AfSubjectClassMask;
struct AfSubjectRecord;
struct AfSubjectSnapshot;
struct AfSubjsubHistoryRequest;
struct AfTargetState;
struct AfTaskCreateRequest;
struct AfTrackingHistory;
struct AfTrendSample;
struct AfUnitEntry;
struct AfUnitPair10ac;
struct AfUnitRecord;
struct AfUnitStateWord5c8;
struct AiprocBufferHandle;
struct BackgroundContext;
struct BackgroundIds;
struct BackgroundParameters;
struct BackgroundPlane;
struct BackgroundTracker;
struct BtAttBearer;
struct BtBondEntry;
struct BtUuid;
struct CalendarRecord;
struct ChaseTableEntry;
struct ConfigurationWordCopy;
struct ControlConfigurationRequest;
struct CropFrame;
struct CropGeometry;
struct CropRectEntry;
struct CropRequest;
struct CurrentFrameConfiguration;
struct DebugCacheClearRequest;
struct DebugMessage;
struct DebugPageSummary;
struct DeviceNotificationPacket;
struct DeviceShortRequest;
struct DirectafRecord;
struct ExifFoundTag;
struct ExifTagRequest;
struct ExifValueLocation;
struct FrameBufferRecord;
struct FrameTimingState;
struct HashElement;
struct HashTable;
struct ImageBuffer;
struct ImageDescriptor;
struct ImgdcBlockB;
struct ImgdcCallbackList;
struct ImgdcProbeRect;
struct ImgdcRegionGrid;
struct ImgdcRegionQueryInput;
struct ImgdcRegionStream;
struct ImgdcState;
struct ImgdcStreamBRequest;
struct ImgdcStreamWindow;
struct LensCommStatus;
struct LensConvertCache;
struct LensConvertContext;
struct LensConvertTables;
struct LensFocusSnapshot;
struct LensIdentRecord;
struct LensPendingRecord;
struct LensTransmitFrame;
struct NameToken;
struct ObjectRequestEntry;
struct Pager;
struct PlaneLayout;
struct RecConditionBlock;
struct RecordBackgroundTask;
struct RecordBlockPool;
struct RecordDispatchState;
struct RecordFrameGeometryRequest;
struct RecordLargeRequest;
struct RecordList;
struct RecordObject;
struct RecordObjectGroup;
struct RecordObjectRequest;
struct RecordOpenSource;
struct RecordOperationInformation;
struct RecordOperationPolicy;
struct RecordParameterTrace;
struct RecordTextLine;
struct RedeyeFilterContext;
struct RequestBlock48;
struct RingBuffer;
struct RtosAlarmOptions;
struct RtosBlockPoolOptions;
struct RtosBytePoolInfo;
struct RtosBytePoolOptions;
struct RtosCountedOptions;
struct RtosCyclicInfo;
struct RtosCyclicOptions;
struct RtosDataQueueOptions;
struct RtosEventFlagInfo;
struct RtosEventFlagOptions;
struct RtosFixedPoolInfo;
struct RtosInterruptHandlerDefinition;
struct RtosMutexInfo;
struct RtosPoolOptions;
struct RtosQueueInfo;
struct RtosQueueMessageOut;
struct RtosSizedObjectOptions;
struct RtosTaskInfo;
struct RtosTaskOptions;
struct RtosTaskStateInfo;
struct RtosWaitPairInfo;
struct SelectPrepParse;
struct SensorCcdBlock;
struct SensorReadoutParams;
struct SensorReadoutWindow;
struct SensorTgSnapshot;
struct SensorTimingRecord;
struct SerialChannelConfig;
struct ServiceBlock;
struct SlotPool;
struct SortEntry;
struct SortList;
struct SortTask;
struct SqlCellInfo;
struct SqlDb;
struct SqlExpr;
struct SqlMemPage;
struct SqlMemValue;
struct SqlPageHeader;
struct SqlParseObject;
struct SqlRenameContext;
struct SqlRenameParse;
struct SqlRenameToken;
struct SqlSelect;
struct SqlValue;
struct SqlWalker;
struct SqlWhereInfo;
struct SqliteBtree;
struct SqliteConnection;
struct SqliteContext;
struct SqliteDb;
struct SqliteExpr;
struct SqliteExprList;
struct SqliteMem;
struct SqlitePager;
struct SqliteSelect;
struct SqliteStrAccum;
struct SqliteTable;
struct SqliteUnpackedRecord;
struct SqliteValueExpr;
struct SqliteVdbe;
struct SqliteWhereScan;
struct SqliteWhereTerm;
struct SqliteWindow;
struct SrcList;
struct StageFinishParameters;
struct TX_BLOCK_POOL_STRUCT;
struct TX_BYTE_POOL_STRUCT;
struct TX_EVENT_FLAGS_GROUP_STRUCT;
struct TX_MUTEX_STRUCT;
struct TX_QUEUE_STRUCT;
struct TX_SEMAPHORE_STRUCT;
struct TX_THREAD_STRUCT;
struct TX_TIMER_INTERNAL_STRUCT;
struct TX_TIMER_STRUCT;
struct TimerDeviceStart;
struct TimerObjectInfo;
struct UiScreen;
struct UiSwipeRecord;
struct VolumeDcimDirectoryTable;
struct VolumeRequest;
struct WhereMaskSet;
struct adjustment_count_row;
struct adjustment_label_row;
struct adjustment_sample_group;
struct adjustment_sample_map;
struct af_alt_mode_fit_input;
struct af_alt_mode_lens_ref;
struct af_alt_mode_request;
struct af_alt_mode_result;
struct af_alt_mode_select_input;
struct af_alt_mode_select_output;
struct af_area_rect;
struct af_area_scale_params;
struct af_context_block30;
struct af_context_block_e8;
struct af_context_pair;
struct af_detection_box;
struct af_detection_candidate_list;
struct af_detection_keys;
struct af_detection_region_scale;
struct af_detection_request_geometry;
struct af_detection_result_entry;
struct af_detection_result_list;
struct af_detection_slot_keys;
struct af_drive_request_view;
struct af_entry_record;
struct af_frame_control;
struct af_frame_size_record;
struct af_mode_step_limit_keys;
struct af_move_triple;
struct af_phase_request_buffers;
struct af_plane_counts;
struct af_readout_window_geometry;
struct af_readout_window_limits;
struct af_request_geometry_block;
struct af_sensor_window_request;
struct af_subject_request_view;
struct af_tag_record;
struct af_tier_drive_pair;
struct af_unit_flags_block;
struct af_unit_wide_block;
struct background_context;
struct background_service_request;
struct boot_information_pair;
struct bt_buffer_pool;
struct bt_connection;
struct bt_entry;
struct bt_link_record;
struct bt_packet;
struct built_in_flash_charge_configuration;
struct codec_chunk_item;
struct codec_context;
struct ct_data_s;
struct current_bounds_notification;
struct current_frame_dispatch_state;
struct current_service_parameters;
struct custom_list_row;
struct custom_slot_info;
struct custom_slot_name;
struct custom_stamp_text;
struct dcfu_execution_value_entry;
struct diagnostic_stream_event;
struct exif_parser;
struct exif_writer_state;
struct extent_run_list;
struct extent_scan_result;
struct extent_span;
struct file_volume_record;
struct flashloader_fault_context;
struct flashloader_loaded_descriptor;
struct flashloader_loaded_segment;
struct flashloader_section;
struct frame_timing_request;
struct fs_chain;
struct fs_location;
struct gles_attachment_record;
struct gles_name_map;
struct gles_name_node;
struct heif_box_context;
struct imgdc_device;
struct imgdc_job_config;
struct imgdc_mvrec_out;
struct imgdc_mvrec_src;
struct imgdc_osd_layer_desc;
struct imgdc_region_probe;
struct imgdc_state_entry;
struct internal_state;
struct jpeg_slot_context;
struct lens_drive_reply;
struct lens_position_record;
struct mbedtls_aes_context;
struct mbedtls_aes_xts_context;
struct mbedtls_aria_context;
struct mbedtls_asn1_buf;
struct mbedtls_asn1_named_data;
struct mbedtls_asn1_sequence;
struct mbedtls_camellia_context;
struct mbedtls_ccm_context;
struct mbedtls_chacha20_context;
struct mbedtls_chachapoly_context;
struct mbedtls_cipher_context_t;
struct mbedtls_cipher_info_t;
struct mbedtls_ctr_drbg_context;
struct mbedtls_des3_context;
struct mbedtls_des_context;
struct mbedtls_dhm_context;
struct mbedtls_ecdh_context;
struct mbedtls_ecdsa_restart_ctx;
struct mbedtls_ecjpake_context;
struct mbedtls_ecp_curve_info;
struct mbedtls_ecp_group;
struct mbedtls_ecp_keypair;
struct mbedtls_ecp_point;
struct mbedtls_ecp_restart_ctx;
struct mbedtls_entropy_context;
struct mbedtls_gcm_context;
struct mbedtls_hmac_drbg_context;
struct mbedtls_lmots_public_t;
struct mbedtls_lms_public_t;
struct mbedtls_md5_context;
struct mbedtls_md_context_t;
struct mbedtls_md_info_t;
struct mbedtls_mpi;
struct mbedtls_pem_context;
struct mbedtls_pk_context;
struct mbedtls_pk_info_t;
struct mbedtls_poly1305_context;
struct mbedtls_ripemd160_context;
struct mbedtls_rsa_context;
struct mbedtls_sha1_context;
struct mbedtls_sha256_context;
struct mbedtls_sha3_context;
struct mbedtls_sha512_context;
struct movie_header_writer;
struct number_format_value;
struct oid_sig_alg_t;
struct osd_work_rect;
struct ov48b_draw_item;
struct ov48b_text_run;
struct psa_aead_operation_s;
struct psa_crypto_driver_pake_inputs_s;
struct psa_crypto_local_input_s;
struct psa_crypto_local_output_s;
struct psa_custom_key_parameters_s;
struct psa_hash_operation_s;
struct psa_key_attributes_s;
struct psa_key_derivation_s;
struct psa_key_slot_s;
struct psa_mac_operation_s;
struct psa_pake_cipher_suite_s;
struct psa_pake_operation_s;
struct psa_sign_hash_interruptible_operation_s;
struct psa_tls12_prf_key_derivation_s;
struct psa_verify_hash_interruptible_operation_s;
struct ptp_property_row;
struct raf_info;
struct redeye_edit_mask_context;
struct redeye_image;
struct redeye_mask_edit;
struct redeye_record_list;
struct ring_buffer;
struct rtos_alarm_packet;
struct rtos_cyclic_packet;
struct rtos_mutex_object;
struct rtos_ring;
struct rtos_task_block;
struct rtos_task_info;
struct rtos_task_node;
struct runtime_limb_block;
struct runtime_locale;
struct runtime_mbstate;
struct runtime_reentrancy;
struct runtime_wchar_state;
struct s53c_diagnostic_packet;
struct service_network_wps_result;
struct slot_measure;
struct slot_record;
struct slot_table;
struct slot_table_88;
struct slot_table_f0;
struct spinlock_request;
struct storage_entry_resolve;
struct storage_request_argument;
struct storage_request_check;
struct storage_request_dispatch;
struct storage_request_pair;
struct storage_request_resolve;
struct storage_request_run;
struct storage_request_status;
struct timer_service_block;
struct timer_slot_request;
struct ui_event_message;
struct ui_event_record;
struct ui_init_block;
struct ui_menu_found_row;
struct ui_menu_group_record;
struct ui_menu_node;
struct ui_menu_page_info;
struct ui_menu_report;
struct ui_menu_row_info;
struct vg_command_context;
struct vg_context;
struct vg_domain;
struct vg_error_state;
struct vg_flush_context;
struct vg_flush_object;
struct vg_flush_owner;
struct vg_font;
struct vg_font_context;
struct vg_font_state;
struct vg_handle_domain;
struct vg_image_state;
struct vg_list_object;
struct vg_mask_state;
struct vg_object;
struct vg_paint;
struct vg_path_registry;
struct vg_release_batch;
struct vg_removed_object;
struct vg_state;
struct work_area_record;

unsigned int _tx_block_allocate(struct TX_BLOCK_POOL_STRUCT *pool_ptr, void **block_ptr, unsigned int wait_option); /* 0x00040040 */
void _tx_block_pool_cleanup(struct TX_THREAD_STRUCT *thread_ptr, unsigned int suspension_sequence); /* 0x0004017c */
unsigned int _tx_block_pool_create(struct TX_BLOCK_POOL_STRUCT *pool_ptr, const char *name_ptr, unsigned int block_size, void *pool_start, unsigned int pool_size); /* 0x00040274 */
unsigned int _tx_block_pool_delete(struct TX_BLOCK_POOL_STRUCT *pool_ptr); /* 0x000403ac */
unsigned int _tx_block_pool_info_get(struct TX_BLOCK_POOL_STRUCT *pool_ptr, const char **name, unsigned int *available_blocks, unsigned int *total_blocks, struct TX_THREAD_STRUCT **first_suspended, unsigned int *suspended_count, struct TX_BLOCK_POOL_STRUCT **next_pool); /* 0x000404b4 */
unsigned int _tx_block_pool_prioritize(struct TX_BLOCK_POOL_STRUCT *pool_ptr); /* 0x00040578 */
unsigned int _tx_block_release(void *block_ptr); /* 0x000406a4 */
unsigned int _tx_byte_allocate(struct TX_BYTE_POOL_STRUCT *pool_ptr, void **memory_ptr, unsigned int memory_size, unsigned int wait_option); /* 0x00040754 */
void _tx_byte_pool_cleanup(struct TX_THREAD_STRUCT *thread_ptr, unsigned int suspension_sequence); /* 0x000408b4 */
unsigned int _tx_byte_pool_create(struct TX_BYTE_POOL_STRUCT *pool_ptr, const char *name_ptr, void *pool_start, unsigned int pool_size); /* 0x000409ac */
unsigned int _tx_byte_pool_delete(struct TX_BYTE_POOL_STRUCT *pool_ptr); /* 0x00040a90 */
unsigned int _tx_byte_pool_info_get(struct TX_BYTE_POOL_STRUCT *pool_ptr, const char **name, unsigned int *available_bytes, unsigned int *fragments, struct TX_THREAD_STRUCT **first_suspended, unsigned int *suspended_count, struct TX_BYTE_POOL_STRUCT **next_pool); /* 0x00040b98 */
unsigned int _tx_byte_pool_prioritize(struct TX_BYTE_POOL_STRUCT *pool_ptr); /* 0x00040c5c */
unsigned char *_tx_byte_pool_search(struct TX_BYTE_POOL_STRUCT *pool_ptr, unsigned int memory_size); /* 0x00040d88 */
unsigned int _tx_byte_release(void *memory_ptr); /* 0x00040f80 */
void _tx_event_flags_cleanup(struct TX_THREAD_STRUCT *thread_ptr, unsigned int suspension_sequence); /* 0x0004115c */
unsigned int _tx_event_flags_create(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr, const char *name_ptr); /* 0x00041260 */
unsigned int _tx_event_flags_delete(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr); /* 0x000412f0 */
unsigned int _tx_event_flags_get(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr, unsigned int requested_flags, unsigned int get_option, unsigned int *actual_flags_ptr, unsigned int wait_option); /* 0x000413f8 */
unsigned int _tx_event_flags_info_get(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr, const char **name, unsigned int *current_flags, struct TX_THREAD_STRUCT **first_suspended, unsigned int *suspended_count, struct TX_EVENT_FLAGS_GROUP_STRUCT **next_group); /* 0x00041584 */
unsigned int _tx_event_flags_set(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr, unsigned int flags_to_set, unsigned int set_option); /* 0x00041638 */
unsigned int _tx_event_flags_set_notify(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr, void (*events_set_notify)(struct TX_EVENT_FLAGS_GROUP_STRUCT *notify_group_ptr)); /* 0x00041960 */
void _tx_initialize_high_level(void); /* 0x00041990 */
void _tx_initialize_kernel_enter(void); /* 0x00041a08 */
void _tx_initialize_low_level(void); /* 0x00041ad0 */
void _tx_mutex_cleanup(struct TX_THREAD_STRUCT *thread_ptr, unsigned int suspension_sequence); /* 0x00041b20 */
void _tx_mutex_thread_release(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00041c18 */
unsigned int _tx_mutex_create(struct TX_MUTEX_STRUCT *mutex_ptr, const char *name_ptr, unsigned int inherit); /* 0x00041c90 */
unsigned int _tx_mutex_delete(struct TX_MUTEX_STRUCT *mutex_ptr); /* 0x00041d40 */
unsigned int _tx_mutex_get(struct TX_MUTEX_STRUCT *mutex_ptr, unsigned int wait_option); /* 0x00041e78 */
unsigned int _tx_mutex_info_get(struct TX_MUTEX_STRUCT *mutex_ptr, const char **name, unsigned int *count, struct TX_THREAD_STRUCT **owner, struct TX_THREAD_STRUCT **first_suspended, unsigned int *suspended_count, struct TX_MUTEX_STRUCT **next_mutex); /* 0x00042068 */
unsigned int _tx_mutex_prioritize(struct TX_MUTEX_STRUCT *mutex_ptr); /* 0x0004212c */
void _tx_mutex_priority_change(struct TX_THREAD_STRUCT *thread_ptr, unsigned int new_priority); /* 0x00042384 */
unsigned int _tx_mutex_put(struct TX_MUTEX_STRUCT *mutex_ptr); /* 0x00042678 */
void _tx_queue_cleanup(struct TX_THREAD_STRUCT *thread_ptr, unsigned int suspension_sequence); /* 0x00042a0c */
unsigned int _tx_queue_create(struct TX_QUEUE_STRUCT *queue_ptr, const char *name_ptr, unsigned int message_size, void *queue_start, unsigned int queue_size); /* 0x00042b10 */
unsigned int _tx_queue_delete(struct TX_QUEUE_STRUCT *queue_ptr); /* 0x00042be8 */
unsigned int _tx_queue_flush(struct TX_QUEUE_STRUCT *queue_ptr); /* 0x00042cf0 */
unsigned int _tx_queue_front_send(struct TX_QUEUE_STRUCT *queue_ptr, void *source_ptr, unsigned int wait_option); /* 0x00042dd8 */
unsigned int _tx_queue_info_get(struct TX_QUEUE_STRUCT *queue_ptr, const char **name, unsigned int *enqueued, unsigned int *available_storage, struct TX_THREAD_STRUCT **first_suspended, unsigned int *suspended_count, struct TX_QUEUE_STRUCT **next_queue); /* 0x00043050 */
unsigned int _tx_queue_prioritize(struct TX_QUEUE_STRUCT *queue_ptr); /* 0x00043114 */
unsigned int _tx_queue_receive(struct TX_QUEUE_STRUCT *queue_ptr, void *destination_ptr, unsigned int wait_option); /* 0x00043240 */
unsigned int _tx_queue_send(struct TX_QUEUE_STRUCT *queue_ptr, void *source_ptr, unsigned int wait_option); /* 0x000435b4 */
unsigned int _tx_queue_send_notify(struct TX_QUEUE_STRUCT *queue_ptr, void (*queue_send_notify)(struct TX_QUEUE_STRUCT *notify_queue_ptr)); /* 0x00043820 */
unsigned int _tx_semaphore_ceiling_put(struct TX_SEMAPHORE_STRUCT *semaphore_ptr, unsigned int ceiling); /* 0x00043850 */
void _tx_semaphore_cleanup(struct TX_THREAD_STRUCT *thread_ptr, unsigned int suspension_sequence); /* 0x00043930 */
unsigned int _tx_semaphore_create(struct TX_SEMAPHORE_STRUCT *semaphore_ptr, const char *name_ptr, unsigned int initial_count); /* 0x00043a28 */
unsigned int _tx_semaphore_delete(struct TX_SEMAPHORE_STRUCT *semaphore_ptr); /* 0x00043ac8 */
unsigned int _tx_semaphore_get(struct TX_SEMAPHORE_STRUCT *semaphore_ptr, unsigned int wait_option); /* 0x00043bd0 */
unsigned int _tx_semaphore_info_get(struct TX_SEMAPHORE_STRUCT *semaphore_ptr, const char **name, unsigned int *current_value, struct TX_THREAD_STRUCT **first_suspended, unsigned int *suspended_count, struct TX_SEMAPHORE_STRUCT **next_semaphore); /* 0x00043ce0 */
unsigned int _tx_semaphore_prioritize(struct TX_SEMAPHORE_STRUCT *semaphore_ptr); /* 0x00043d8c */
unsigned int _tx_semaphore_put(struct TX_SEMAPHORE_STRUCT *semaphore_ptr); /* 0x00043eb8 */
unsigned int _tx_semaphore_put_notify(struct TX_SEMAPHORE_STRUCT *semaphore_ptr, void (*semaphore_put_notify)(struct TX_SEMAPHORE_STRUCT *notify_semaphore_ptr)); /* 0x00043f78 */
unsigned int _tx_thread_create(struct TX_THREAD_STRUCT *thread_ptr, const char *name_ptr, void (*entry_function)(unsigned int id), unsigned int entry_input, void *stack_start, unsigned int stack_size, unsigned int priority, unsigned int preempt_threshold, unsigned int time_slice, unsigned int auto_start); /* 0x000442a0 */
unsigned int _tx_thread_delete(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00044490 */
unsigned int _tx_thread_entry_exit_notify(struct TX_THREAD_STRUCT *thread_ptr, void (*thread_entry_exit_notify)(struct TX_THREAD_STRUCT *notify_thread_ptr, unsigned int id)); /* 0x00044520 */
void kernel_task_disable_fp(void); /* 0x00044550 */
void kernel_task_enable_fp(void); /* 0x00044588 */
struct TX_THREAD_STRUCT *_tx_thread_identify(void); /* 0x000445c4 */
unsigned int _tx_thread_info_get(struct TX_THREAD_STRUCT *thread_ptr, const char **name, unsigned int *state, unsigned int *run_count, unsigned int *priority, unsigned int *preemption_threshold, unsigned int *time_slice, struct TX_THREAD_STRUCT **next_thread, struct TX_THREAD_STRUCT **next_suspended_thread); /* 0x000445f8 */
void _tx_thread_initialize(void); /* 0x000446c0 */
uint64_t _tx_thread_interrupt_control(uint64_t new_posture); /* 0x00044788 */
unsigned int _tx_thread_preemption_change(struct TX_THREAD_STRUCT *thread_ptr, unsigned int new_threshold, unsigned int *old_threshold); /* 0x000447c0 */
void _tx_thread_relinquish(void); /* 0x00044dc8 */
unsigned int _tx_thread_reset(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00045038 */
unsigned int _tx_thread_resume(struct TX_THREAD_STRUCT *thread_ptr); /* 0x000450dc */
void _tx_thread_shell_entry(void); /* 0x00045320 */
unsigned int _tx_thread_sleep(unsigned int timer_ticks); /* 0x000453c8 */
unsigned int _tx_thread_smp_core_exclude(struct TX_THREAD_STRUCT *thread_ptr, unsigned int exclusion_map); /* 0x000454b4 */
unsigned int _tx_thread_smp_core_exclude_get(struct TX_THREAD_STRUCT *thread_ptr, unsigned int *exclusion_map_ptr); /* 0x000455d0 */
unsigned int _tx_thread_smp_core_get(void); /* 0x00045618 */
void _tx_thread_smp_core_preempt(unsigned int core_index); /* 0x00045628 */
unsigned int _tx_thread_smp_current_state_get(void); /* 0x00045650 */
struct TX_THREAD_STRUCT *kernel_current_task(void); /* 0x00045698 */
void _tx_thread_smp_high_level_initialize(void); /* 0x000456c0 */
unsigned int _tx_thread_smp_protect(void); /* 0x000457b0 */
void _tx_thread_smp_rebalance_execute_list(unsigned int core_index); /* 0x00045820 */
void _tx_thread_smp_unprotect(unsigned int interrupt_save); /* 0x00045c70 */
void _tx_thread_stack_analyze(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00045cf0 */
void _tx_thread_stack_build(struct TX_THREAD_STRUCT *thread_ptr, void (*function_ptr)(void)); /* 0x00045e00 */
unsigned int _tx_thread_suspend(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00045e98 */
void _tx_thread_system_preempt_check(void); /* 0x00045f7c */
unsigned int _tx_thread_smp_remap_solution_find(struct TX_THREAD_STRUCT *thread_ptr, unsigned int available_cores, unsigned int possible_cores, unsigned int test_cores); /* 0x00046040 */
void _tx_thread_smp_core_interrupt(struct TX_THREAD_STRUCT *thread_ptr, unsigned int current_core, unsigned int target_core); /* 0x00046178 */
void _tx_thread_smp_execute_list_setup(unsigned int core_index); /* 0x000461d0 */
void _tx_thread_system_resume(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00046228 */
void _tx_thread_system_return(void); /* 0x00046940 */
void _tx_thread_system_suspend(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00046a50 */
unsigned int _tx_thread_terminate(struct TX_THREAD_STRUCT *thread_ptr); /* 0x0004720c */
void _tx_thread_time_slice(void); /* 0x00047360 */
unsigned int _tx_thread_time_slice_change(struct TX_THREAD_STRUCT *thread_ptr, unsigned int new_time_slice, unsigned int *old_time_slice); /* 0x00047510 */
void _tx_thread_timeout(unsigned int timeout_input); /* 0x00047588 */
unsigned int _tx_thread_wait_abort(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00047614 */
unsigned int _tx_time_get(void); /* 0x000476f4 */
void _tx_time_set(unsigned int new_time); /* 0x00047720 */
unsigned int _tx_timer_activate(struct TX_TIMER_STRUCT *timer_ptr); /* 0x0004774c */
unsigned int _tx_timer_change(struct TX_TIMER_STRUCT *timer_ptr, unsigned int initial_ticks, unsigned int reschedule_ticks); /* 0x000477ac */
unsigned int _tx_timer_create(struct TX_TIMER_STRUCT *timer_ptr, const char *name_ptr, void (*expiration_function)(unsigned int id), unsigned int expiration_input, unsigned int initial_ticks, unsigned int reschedule_ticks, unsigned int auto_activate); /* 0x000477f8 */
unsigned int _tx_timer_deactivate(struct TX_TIMER_STRUCT *timer_ptr); /* 0x000478e8 */
unsigned int _tx_timer_delete(struct TX_TIMER_STRUCT *timer_ptr); /* 0x00047a14 */
unsigned int _tx_timer_info_get(struct TX_TIMER_STRUCT *timer_ptr, const char **name, unsigned int *active, unsigned int *remaining_ticks, unsigned int *reschedule_ticks, struct TX_TIMER_STRUCT **next_timer); /* 0x00047ae4 */
void _tx_timer_initialize(void); /* 0x00047c1c */
void _tx_timer_system_activate(struct TX_TIMER_INTERNAL_STRUCT *timer_ptr); /* 0x00047edc */
void _tx_timer_system_deactivate(struct TX_TIMER_INTERNAL_STRUCT *timer_ptr); /* 0x00047f68 */
void _tx_timer_thread_entry_loop(void); /* 0x00047fd0 */
unsigned int _txe_block_pool_create(struct TX_BLOCK_POOL_STRUCT *pool_ptr, const char *name_ptr, unsigned int block_size, void *pool_start, unsigned int pool_size); /* 0x00048390 */
unsigned int _txe_block_pool_delete(struct TX_BLOCK_POOL_STRUCT *pool_ptr); /* 0x000484d4 */
unsigned int _txe_byte_pool_create(struct TX_BYTE_POOL_STRUCT *pool_ptr, const char *name_ptr, void *pool_start, unsigned int pool_size); /* 0x00048714 */
unsigned int _txe_byte_pool_delete(struct TX_BYTE_POOL_STRUCT *pool_ptr); /* 0x00048844 */
unsigned int _txe_event_flags_create(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr, const char *name_ptr); /* 0x000489dc */
unsigned int _txe_event_flags_delete(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr); /* 0x00048ad8 */
unsigned int _txe_event_flags_get(struct TX_EVENT_FLAGS_GROUP_STRUCT *group_ptr, unsigned int requested_flags, unsigned int get_option, unsigned int *actual_flags_ptr, unsigned int wait_option); /* 0x00048b50 */
unsigned int _txe_mutex_create(struct TX_MUTEX_STRUCT *mutex_ptr, const char *name_ptr, unsigned int inherit); /* 0x00048d00 */
unsigned int _txe_mutex_delete(struct TX_MUTEX_STRUCT *mutex_ptr); /* 0x00048e10 */
unsigned int _txe_mutex_get(struct TX_MUTEX_STRUCT *mutex_ptr, unsigned int wait_option); /* 0x00048e88 */
unsigned int _txe_queue_create(struct TX_QUEUE_STRUCT *queue_ptr, const char *name_ptr, unsigned int message_size, void *queue_start, unsigned int queue_size, unsigned int queue_control_block_size); /* 0x00049020 */
unsigned int _txe_queue_delete(struct TX_QUEUE_STRUCT *queue_ptr); /* 0x00049178 */
unsigned int _txe_semaphore_create(struct TX_SEMAPHORE_STRUCT *semaphore_ptr, const char *name_ptr, unsigned int initial_count); /* 0x00049540 */
unsigned int _txe_semaphore_delete(struct TX_SEMAPHORE_STRUCT *semaphore_ptr); /* 0x0004962c */
unsigned int _txe_semaphore_get(struct TX_SEMAPHORE_STRUCT *semaphore_ptr, unsigned int wait_option); /* 0x000496a4 */
unsigned int _txe_thread_delete(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00049b08 */
void _txe_thread_relinquish(void); /* 0x00049d14 */
unsigned int _txe_thread_reset(struct TX_THREAD_STRUCT *thread_ptr); /* 0x00049d3c */
unsigned int _txe_timer_create(struct TX_TIMER_STRUCT *timer_ptr, const char *name_ptr, void (*expiration_function)(unsigned int id), unsigned int expiration_input, unsigned int initial_ticks, unsigned int reschedule_ticks, unsigned int auto_activate); /* 0x0004a038 */
int32_t rtos_kernel_task_start(int32_t task_id); /* 0x0004b0fc */
void rtos_kernel_task_start_cancel(int32_t task_id); /* 0x0004b2f4 */
int32_t rtos_kernel_task_wakeup_cancel(int32_t task_id); /* 0x0004b388 */
int32_t rtos_kernel_task_priority_change(int32_t task_id, uint32_t priority); /* 0x0004b42c */
int32_t rtos_kernel_event_flag_clear(int32_t flag_id, uint64_t mask); /* 0x0004b67c */
void rtos_kernel_alarm_expire(uint32_t object_address); /* 0x0004b740 */
unsigned int rtos_kernel_alarm_object_create(unsigned int id, const struct rtos_alarm_packet *packet); /* 0x0004b770 */
int32_t rtos_kernel_alarm_create(int32_t alarm_id, const struct RtosAlarmOptions *options); /* 0x0004b818 */
void rtos_kernel_cyclic_expire(uint32_t object_address); /* 0x0004b944 */
unsigned int rtos_kernel_cyclic_object_create(unsigned int id, const struct rtos_cyclic_packet *packet); /* 0x0004b9b0 */
int32_t rtos_kernel_cyclic_create(int32_t cyclic_id, const struct RtosCyclicOptions *options); /* 0x0004ba8c */
int32_t rtos_kernel_queue_construct(int32_t queue_id, const struct RtosDataQueueOptions *options); /* 0x0004bbd4 */
int32_t rtos_kernel_queue_create(int32_t queue_id, const struct RtosDataQueueOptions *options); /* 0x0004bc90 */
int32_t rtos_kernel_event_flag_create(int32_t flag_id, const struct RtosEventFlagOptions *options); /* 0x0004bdec */
uint32_t rtos_kernel_ring_put_record(struct rtos_ring *ring, const uint8_t *data, uint32_t length); /* 0x0004bf08 */
void rtos_sized_object_construct(int32_t object_id, const struct RtosSizedObjectOptions *options); /* 0x0004c090 */
void rtos_sized_object_create(int32_t object_id, const struct RtosSizedObjectOptions *options); /* 0x0004c148 */
int32_t rtos_kernel_pool_construct(int32_t pool_id, const struct RtosBlockPoolOptions *options); /* 0x0004c420 */
int32_t rtos_kernel_queue_attach(int32_t pool_id, const struct RtosPoolOptions *options); /* 0x0004c538 */
int32_t rtos_kernel_byte_pool_construct(int32_t pool_id, const struct RtosBytePoolOptions *options); /* 0x0004c674 */
int32_t rtos_kernel_variable_pool_create(int32_t pool_id, const struct RtosBytePoolOptions *options); /* 0x0004c768 */
int32_t rtos_kernel_mutex_create(int32_t mutex_id, const struct RtosCountedOptions *options); /* 0x0004c8e8 */
int32_t rtos_kernel_task_construct(int32_t task_id, const struct RtosTaskOptions *options); /* 0x0004cd20 */
int32_t rtos_kernel_task_attach(int32_t task_id, const struct RtosTaskOptions *options); /* 0x0004ceb8 */
void rtos_kernel_interrupt_handler_define(uint32_t index, const struct RtosInterruptHandlerDefinition *definition); /* 0x0004d1a8 */
int32_t rtos_kernel_queue_delete(int32_t queue_id); /* 0x0004d3b8 */
int32_t rtos_kernel_event_flags_delete(uint32_t id); /* 0x0004d674 */
void rtos_sized_object_delete(int32_t object_id); /* 0x0004d854 */
int32_t rtos_kernel_variable_pool_delete(int32_t pool_id); /* 0x0004def0 */
int32_t rtos_kernel_mutex_delete(uint32_t id); /* 0x0004e0f0 */
void rtos_kernel_dispatch_disable(void); /* 0x0004e8d0 */
int32_t rtos_kernel_task_delay(uint32_t ms); /* 0x0004e938 */
void rtos_kernel_dispatch_clear(void); /* 0x0004ea5c */
void rtos_kernel_task_exit_delete(void); /* 0x0004eb58 */
void rtos_kernel_task_exit(void); /* 0x0004ebd4 */
int32_t rtos_pool_allocate_wait(uint32_t pool, uint32_t size, uint8_t **allocation); /* 0x0004f340 */
int32_t rtos_task_word_load(uint32_t task, int32_t *out); /* 0x0004f3f8 */
int32_t rtos_kernel_task_id_get(int32_t *out); /* 0x0004f4b8 */
int32_t rtos_kernel_time_get(uint64_t *out); /* 0x0004f54c */
void rtos_task_start_from_isr(uint32_t task_id); /* 0x0004f5b8 */
void rtos_cpu_lock_from_isr(void); /* 0x0004f794 */
int32_t rtos_queue_message_alloc_from_isr(uint32_t pool, uint8_t **out); /* 0x0004f804 */
int32_t rtos_queue_message_send_from_isr(uint32_t queue, const uint8_t *message); /* 0x0004f894 */
int32_t rtos_kernel_ready_queue_rotate_from_isr(uint32_t priority); /* 0x0004fa6c */
int32_t rtos_event_set_from_isr(uint32_t id, uint32_t bits); /* 0x0004fb08 */
int32_t rtos_mutex_release_alt(uint32_t lock); /* 0x0004fb88 */
void rtos_cpu_unlock_from_isr(void); /* 0x0004fc00 */
int32_t rtos_task_wakeup_from_isr(uint32_t task); /* 0x0004fc78 */
void rtos_cpu_lock(void); /* 0x0004fdb8 */
int32_t rtos_kernel_mutex_lock_wait(uint32_t mutex); /* 0x0004fe30 */
int32_t rtos_pool_allocate(uint32_t pool, uint32_t size, uint8_t **allocation); /* 0x00050018 */
int32_t rtos_kernel_mutex_lock_poll(uint32_t mutex); /* 0x000500d0 */
int32_t rtos_event_get_poll(uint32_t flag_id, uint64_t mask, uint32_t option, uint64_t *actual); /* 0x00050154 */
int32_t rtos_kernel_mutex_try(uint32_t lock); /* 0x0005021c */
int32_t rtos_queue_message_get(uint32_t queue, const uint8_t **message); /* 0x000502a0 */
int32_t rtos_queue_message_send(uint32_t queue, const uint8_t *message); /* 0x00050468 */
int32_t rtos_queue_message_get_wait(uint32_t queue, const uint8_t **message); /* 0x000505b4 */
int32_t timer_object_info_get(int32_t timer_id, struct TimerObjectInfo *info); /* 0x0005077c */
int32_t rtos_kernel_cyclic_info_get(int32_t cyclic_id, struct RtosCyclicInfo *info); /* 0x000508f4 */
void rtos_kernel_queue_info_get(int32_t queue_id, struct RtosQueueInfo *info); /* 0x00050a04 */
void rtos_kernel_event_flag_info_get(int32_t flag_id, struct RtosEventFlagInfo *info); /* 0x00050aec */
int32_t rtos_kernel_fixed_pool_info_get(int32_t pool_id, struct RtosFixedPoolInfo *info); /* 0x00050d94 */
void rtos_kernel_byte_pool_info_get(int32_t pool_id, struct RtosBytePoolInfo *info); /* 0x00050e64 */
int32_t rtos_kernel_mutex_info_get(int32_t mutex_id, struct RtosMutexInfo *info); /* 0x00050f50 */
void rtos_kernel_wait_pair_info_get(int32_t pair_id, struct RtosWaitPairInfo *info); /* 0x00051034 */
void rtos_kernel_task_id_lookup(uint32_t info_id, uint32_t *task_id_out); /* 0x0005111c */
int32_t rtos_kernel_task_info_get(int32_t task_id, struct RtosTaskInfo *info); /* 0x00051280 */
void rtos_kernel_task_state_get(int32_t task_id, struct RtosTaskStateInfo *info); /* 0x0005148c */
int32_t rtos_queue_message_free(uint32_t queue, const uint8_t *message); /* 0x00051640 */
int32_t rtos_pool_release(uint32_t pool, uint8_t *allocation); /* 0x000517ec */
void rtos_kernel_task_wait_abort(int32_t task_id); /* 0x00051a8c */
int32_t rtos_kernel_ready_queue_rotate(uint32_t priority); /* 0x00051bd8 */
void rtos_kernel_task_deliver_by_key(uint32_t key, const uint8_t *data, uint32_t count); /* 0x00051c88 */
int32_t rtos_kernel_task_resume_count(int32_t task_id); /* 0x00051e10 */
int32_t rtos_event_set(uint32_t id, uint32_t bits); /* 0x000521fc */
int32_t rtos_kernel_time_set(const uint64_t *time); /* 0x00052284 */
int32_t rtos_kernel_semaphore_put(uint32_t semaphore_id); /* 0x000522f8 */
int32_t rtos_mutex_release_raw(uint32_t lock); /* 0x00052420 */
int32_t rtos_kernel_current_task_counter_wait(void); /* 0x000524a0 */
int32_t rtos_queue_message_wait_forever(int32_t queue_id, uint64_t value); /* 0x000525ac */
int32_t rtos_queue_message_request(int32_t queue_id, void *message); /* 0x000528e8 */
int32_t rtos_kernel_alarm_start(int32_t alarm_id, uint64_t time_ms); /* 0x00052a44 */
int32_t rtos_kernel_cyclic_start(int32_t cyclic_id); /* 0x00052b10 */
void rtos_kernel_task_reset_resume(int32_t task_id, uint64_t restart_value); /* 0x00052bf4 */
int32_t rtos_kernel_alarm_stop(int32_t alarm_id); /* 0x00052cd4 */
int32_t rtos_kernel_cyclic_stop(int32_t cyclic_id); /* 0x00052d58 */
int32_t rtos_kernel_task_suspend(int32_t task_id); /* 0x00052e18 */
uint64_t rtos_kernel_task_find_wait_flags(struct rtos_task_node *head, uint32_t mask); /* 0x00053420 */
uint64_t rtos_kernel_task_find_wait_kind(struct rtos_task_node *head, uint32_t kind); /* 0x00053454 */
int32_t rtos_kernel_task_terminate(int32_t task_id); /* 0x000538fc */
int32_t rtos_kernel_fixed_pool_allocate(uint32_t pool_id, uint8_t **block, uint64_t timeout); /* 0x00053a00 */
int32_t rtos_variable_pool_allocate_wait(uint32_t pool_id, uint32_t size, uint8_t **allocation, uint64_t timeout); /* 0x00053cac */
int32_t rtos_pool_allocate_timed(uint32_t pool_id, uint32_t size, uint8_t **allocation, uint64_t timeout); /* 0x00053ec0 */
int32_t rtos_kernel_mutex_lock_core(uint32_t mutex_id, uint64_t timeout); /* 0x00053f84 */
int32_t rtos_kernel_mutex_lock_timed(uint32_t mutex_id, uint64_t timeout); /* 0x000542bc */
int32_t rtos_queue_message_get_core(uint32_t queue, const uint8_t **message, uint64_t timeout); /* 0x00054354 */
int32_t rtos_queue_message_get_timed(uint32_t queue, const uint8_t **message, int64_t timeout); /* 0x0005460c */
int32_t rtos_message_pool_allocate_wait(uint32_t id, uint8_t **out, uint64_t timeout); /* 0x00054ae0 */
int32_t rtos_message_pool_allocate_timed(int32_t id, uint8_t **out, uint64_t timeout); /* 0x00054cc4 */
int32_t rtos_kernel_current_task_counter_wait_timed(int64_t timeout); /* 0x00054d80 */
int32_t rtos_data_queue_send_timed(int32_t queue_id, uint64_t payload, int64_t timeout); /* 0x00055190 */
void rtos_message_queue_receive_timed(int32_t queue_id, void *buffer, uint32_t size, int64_t timeout); /* 0x00055510 */
int32_t rtos_event_get(uint32_t flag_id, uint64_t mask, uint32_t option, uint64_t *actual, int64_t timeout); /* 0x00055838 */
int32_t rtos_mutex_take_raw(uint32_t lock, int64_t timeout); /* 0x00055ae4 */
struct rtos_task_block *rtos_task_block_of_thread(struct rtos_task_block *thread); /* 0x00055c70 */
void rtos_kernel_task_suspend_cleanup(void *thread, uint32_t sequence); /* 0x00055ce8 */
void *rtos_byte_pool_alloc_nowait(uint32_t size); /* 0x00055e44 */
void rtos_services_init(void *pool_start); /* 0x00055eac */
void ui_sys_task_start(void); /* 0x00055ff0 */
void rtos_task_entry_trampoline(uint32_t task_address); /* 0x0005609c */
void rtos_mutex_hand_over(struct rtos_mutex_object *mutex, uint32_t priority); /* 0x00056120 */
void rtos_kernel_task_reinitialize(struct rtos_task_block *task); /* 0x000562a8 */
void rtos_cpu_unlock(void); /* 0x000564a4 */
int32_t rtos_kernel_mutex_unlock(uint32_t mutex_id); /* 0x00056560 */
int32_t rtos_lock_take_forever(int32_t lock); /* 0x000568cc */
int32_t rtos_kernel_task_wakeup(int32_t task_id); /* 0x00056950 */
int32_t rtos_kernel_task_affinity_get(int32_t task_id, uint32_t *cores); /* 0x00056a9c */
int32_t rtos_kernel_task_affinity_set(int32_t task_id, uint32_t cores); /* 0x00056b50 */
void trace_entry_publish(uint32_t index); /* 0x00056e2c */
void trace_ring_log_core_service_event(uint16_t param_1, uint32_t param_2, uint32_t param_3); /* 0x000573b0 */
void trace_ring_log_tagged_tick(uint16_t service, uint16_t code); /* 0x00057548 */
void rtos_error_log(uint32_t service, uint32_t id, int32_t status); /* 0x00057670 */
void trace_ring_log_service_tick(uint16_t service, uint32_t code); /* 0x000577f8 */
void diagnostic_stream_trace(uint32_t mode, uint32_t tag, uint32_t first, uint32_t second); /* 0x00057910 */
void trace_ring_log_tag_words(uint16_t tag, uint32_t first, uint32_t second, uint32_t third); /* 0x00057a3c */
void trace_ring_log_raw14(const uint8_t *bytes); /* 0x00057b30 */
void trace_ring_log_text14(const char *text); /* 0x00057c1c */
void trace_ring_log_word_pair(uint32_t first, uint32_t second); /* 0x00057d28 */
void trace_ring_log_timed_pair(uint32_t first, uint32_t second); /* 0x00057fac */
void trace_ring_log_command_event(int32_t category, int32_t value); /* 0x00058220 */
void trace_ring_copy_out(void *destination); /* 0x00058354 */
void trace_enable_set(uint32_t mode); /* 0x00058378 */
void slot_pointer_register(uint32_t row, uint64_t value); /* 0x00058578 */
void slot_pointer_unregister(uint32_t row, uint64_t value); /* 0x000585f8 */
uint32_t rtos_current_task_id(void); /* 0x0005883c */
uint32_t cpu_spsel_is_set(void); /* 0x0005888c */
uint32_t cpu_irq_masked(void); /* 0x000588c8 */
uint32_t mmu_walk_level(uint32_t level, uint64_t *table, uint64_t va, uint64_t arg3, uint64_t arg4, uint64_t arg5); /* 0x00059108 */
uint64_t mmu_boot_map_and_enable(void); /* 0x00059324 */
uint32_t mmu_range_checked_map(uint64_t base, uint64_t size); /* 0x0005946c */
void gic_spi_group_set(uint32_t mode); /* 0x0005b004 */
void gic_spi_disable_all(void); /* 0x0005b090 */
void gic_redistributor_group_set(uint32_t core, uint32_t mode); /* 0x0005b110 */
void gic_sgi_send(uint32_t target_list, uint32_t interrupt_id, uint32_t group); /* 0x0005b2c0 */
void kernel_start_after_init(void *pool_start); /* 0x0005b338 */
uint64_t data_cache_enable(void); /* 0x0005b820 */
void cache_clean_invalidate_range(uint64_t address, uint64_t size); /* 0x0005b880 */
void cache_range_operation(uint64_t address, uint64_t size, uint32_t operation); /* 0x0005b8a0 */
uint64_t cpu_core_index_get(void); /* 0x0005ba30 */
void rtos_kernel_task_name(uint64_t id, const char *name); /* 0x0005bb48 */
void caches_sctlr_enable(void); /* 0x0005bbe4 */
void dcache_invalidate_all(void); /* 0x0005bc14 */
uint64_t cpu_read_midr_el1(void); /* 0x0005bca8 */
uint64_t cpu_read_mpidr_el1(void); /* 0x0005bcb0 */
uint64_t cpu_read_context_id(void); /* 0x0005bcb8 */
void cpu_write_context_id(uint64_t context_id); /* 0x0005bcc0 */
uint8_t *memory_set_bytes(uint8_t *dst, uint8_t value, uint32_t count); /* 0x0005bcc8 */
int32_t memory_compare_bytes(const void *left, const void *right, uint32_t size); /* 0x0005be70 */
int32_t hw_timer_write_reg(uint32_t unit, uint32_t reg, uint32_t value); /* 0x0005bf48 */
int32_t hw_timer_read_reg_100(uint32_t timer, uint32_t *value); /* 0x0005c210 */
int32_t hw_timer_read_reg_104(uint32_t timer, uint32_t *value); /* 0x0005c290 */
int32_t hw_timer_time_to_ticks(uint32_t time_unit, uint32_t value, uint32_t *ticks); /* 0x0005c48c */
int32_t hw_timer_time_limit(uint32_t time_unit, uint32_t *value); /* 0x0005c554 */
int32_t hw_timer_ticks_to_ns(uint32_t ticks, uint32_t *ns); /* 0x0005c5cc */
int32_t hw_timer_kind0_stop(uint32_t unit); /* 0x0005c634 */
int32_t hw_timer_kind0_start(uint32_t unit, uint32_t mode, uint32_t time, uint32_t time_unit); /* 0x0005c688 */
int32_t hw_timer_unit_config(uint32_t unit, uint32_t mode, uint32_t value, uint32_t config_bits, uint32_t timer_a, uint32_t timer_b); /* 0x0005cb8c */
int32_t hw_timer_unit_clear(uint32_t unit, uint32_t mode, uint32_t selector); /* 0x0005cccc */
int32_t hw_timer_read_reg_310(uint32_t unit, uint32_t *value); /* 0x0005d068 */
void hw_timer_read_reg_314(uint32_t unit, uint32_t *value); /* 0x0005d1b8 */
int32_t hw_timer_kind1_start(uint32_t unit, uint32_t time, uint32_t time_unit); /* 0x0005d3c8 */
int32_t gic_interrupt_class(uint32_t interrupt_id); /* 0x0005d428 */
int32_t gic_interrupt_priority_set(uint32_t interrupt_id, uint32_t priority); /* 0x0005d454 */
int32_t gic_interrupt_trigger_set(uint32_t interrupt_id, uint32_t mode); /* 0x0005d554 */
int32_t gic_interrupt_enable(uint32_t interrupt_id); /* 0x0005d664 */
void gic_interrupt_disable(uint32_t interrupt_id); /* 0x0005d718 */
void gic_interrupt_init(uint32_t interrupt_id, uint32_t target); /* 0x0005d7cc */
void gic_sgi1r_write(uint32_t interrupt_id, uint32_t target_list, uint32_t routing); /* 0x0005d950 */
void gic_interrupt_state_get(uint32_t interrupt_id, uint32_t *active, uint32_t *pending); /* 0x0005d9ac */
void gic_interrupt_group_set(uint32_t interrupt_id, uint32_t group); /* 0x0005dadc */
void gic_interrupt_cfg_field_write(uint32_t interrupt_id, uint32_t value); /* 0x0005dcd0 */
void paf_register_write32(uint64_t address, uint32_t value); /* 0x0005de10 */
uint32_t imgdc_register_read(uint64_t address); /* 0x0005de38 */
uint16_t register_read16(const uint8_t *base); /* 0x0005de40 */
void data_sync_barrier(void); /* 0x0005de50 */
uint64_t cpu_read_esr_el1(void); /* 0x011010e4 */
uint64_t cpu_read_far_el1(void); /* 0x011010ec */
void file_layer_finish_a(uint32_t status); /* 0x0110112c */
uint32_t file_open_checked(uint32_t path_kind, const char *path, uint32_t mode, void *callback, uint32_t *handle); /* 0x011011b0 */
int32_t volume_index_of_slot(uint32_t slot); /* 0x01101450 */
uint8_t volume_letter(uint32_t index); /* 0x011014a0 */
int32_t volume_index_from_letter(int8_t letter); /* 0x011014c8 */
int32_t volume_state(uint32_t volume); /* 0x011014f4 */
uint32_t volume_info_get(uint32_t volume, uint32_t kind, void *out); /* 0x01101520 */
void volume_operation_with_callback(uint32_t volume, uint64_t arg); /* 0x01101a30 */
int32_t volume_base_path_get(uint64_t volume, uint64_t arg1, char *path); /* 0x01101b68 */
int32_t volume_stat_get(uint64_t volume, void *out); /* 0x01101bd0 */
uint32_t volume_query_pair_get(uint32_t volume, void *first, void *second); /* 0x01101c78 */
uint32_t volume_dcim_directory_list_get(uint32_t volume, struct VolumeDcimDirectoryTable *table); /* 0x01101cf0 */
uint32_t file_volume_finish_notify(uint32_t volume, void (*notify)(void *context, uint32_t result), void *context); /* 0x01102290 */
uint32_t file_record_finish_notify(void (*notify)(void *record, uint32_t result), struct file_volume_record *record); /* 0x0110230c */
void file_path_check_finish(const char *path); /* 0x01102584 */
int32_t file_get_information(const char *path, void *record, void *information); /* 0x011026d8 */
uint32_t file_path_mode_finish(const char *path, uint32_t mode); /* 0x01102890 */
int file_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x01102914 */
uint32_t file_open(const char *path, int mode, void *callback, uint32_t *handle); /* 0x0110299c */
uint32_t file_read(void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x011029dc */
uint32_t file_write(const void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x01102a3c */
uint32_t file_seek(uint32_t handle, uint64_t offset, uint32_t whence, void *callback); /* 0x01102a9c */
uint32_t file_close(uint32_t handle, void *callback); /* 0x01102aec */
void file_two_path_finish(const char *first, const char *second); /* 0x01102cf4 */
uint32_t file_path_validate_short(uint32_t kind, const char *path); /* 0x01102da8 */
int8_t storage_drive_letter(int32_t drive); /* 0x01102ed4 */
int32_t storage_drive_index(uint8_t selector); /* 0x01102f0c */
uint32_t storage_state_read(uint32_t *state_out, uint64_t *handle_out); /* 0x011033c4 */
uint32_t storage_triple_read(uint32_t *out); /* 0x011034a8 */
int32_t storage_drive_sectors_read(uint32_t drive, uint32_t sector, uint32_t count, void *buffer); /* 0x01104cc0 */
int32_t storage_drive_sectors_write(uint32_t drive, uint32_t sector, uint32_t count, const void *buffer); /* 0x01104de0 */
uint32_t storage_drive_triple_read(uint32_t drive, uint32_t *block); /* 0x01105018 */
int32_t table_entry_read(uint8_t *table, uint32_t entry_index, uint32_t *entry_out); /* 0x011053dc */
int32_t extent_scan_runs(uint8_t *volume, const struct extent_span *source, uint32_t block_count, uint32_t segment_blocks, struct extent_run_list *runs); /* 0x01105428 */
int32_t extent_run_consume(uint8_t *volume, struct extent_span *span, uint32_t block_count, struct extent_run_list *runs, uint32_t *end_out); /* 0x01105614 */
int32_t extent_scan_begin(uint8_t *volume, const struct extent_span *source, uint32_t count, uint32_t flag, struct extent_run_list *runs); /* 0x0110576c */
void extent_runs_flush(struct extent_run_list *accumulator, uint32_t base, struct extent_run_list *list); /* 0x01105c00 */
int32_t extent_chain_lookup(uint8_t *table, uint32_t offset, uint32_t size); /* 0x01106338 */
int32_t extent_scan_step(uint8_t *volume, uint32_t mode, struct extent_scan_result *result, uint32_t flag); /* 0x011074f4 */
int32_t file_chain_cursor_step(uint8_t *volume, uint32_t *result_word, uint8_t *state); /* 0x01107930 */
int32_t state_1390_set_or_finish(uint8_t *object, uint32_t flag); /* 0x01107a98 */
int32_t fat_chain_state_writeback(uint8_t *volume, uint8_t *last, uint32_t *state); /* 0x01107e6c */
int32_t fat_chain_skip_clusters(uint8_t *volume, const uint32_t *start, uint32_t skip, uint32_t *position); /* 0x011085c0 */
int32_t fat_volume_label_find(uint8_t *volume, uint8_t *entry_out, uint32_t *root_out, uint32_t *index_out); /* 0x01108658 */
int32_t fat_directory_remove_trailing_lfn(uint8_t *volume, uint32_t *chain_start, uint32_t cluster, uint32_t index); /* 0x01108804 */
int32_t fat_file_commit_chain(uint8_t *volume, uint32_t last_cluster, uint32_t *cluster); /* 0x011089a4 */
void fat_volume_label_copy(const char *label, char *buffer); /* 0x01108a94 */
int32_t fat_chain_collect_pending_run(uint8_t *volume, uint32_t *pending, uint32_t cluster); /* 0x011091b0 */
int32_t fat_chain_flush_pending_run(uint8_t *volume, uint32_t *pending); /* 0x01109290 */
int32_t fat_directory_next_entry(uint8_t *volume, uint8_t *list, uint16_t *name, uint32_t *sequence, uint32_t *extra, uint8_t **entry_ptr); /* 0x01109b08 */
int32_t fat_directory_count_entries(uint8_t *volume, const int32_t *scan_start, uint32_t *file_entries, uint32_t *directory_entries); /* 0x01109d04 */
int32_t fat_directory_lookup_name(uint8_t *volume, const void *dir, const uint16_t *name, uint32_t *out_value, uint32_t *out_index, void *record, uint64_t arg6); /* 0x01109ddc */
int32_t fat_directory_entry_update(uint8_t *volume, const void *location, uint32_t root_start, uint32_t index, const uint8_t *entry_source, const uint8_t *extra); /* 0x0110a438 */
void volume_dir_cursor_init(const uint8_t *volume, const uint32_t *cluster, uint8_t *cursor); /* 0x0110b4dc */
void *volume_context_get(int32_t number); /* 0x0110ecec */
uint8_t *volume_file_record_find(const uint8_t *volume, const void *path); /* 0x0110eddc */
void *file_record_get(int32_t number); /* 0x0110ef4c */
void volume_file_record_release(uint8_t *volume, uint8_t *record); /* 0x0110efa0 */
void volume_file_records_drain(uint8_t *volume); /* 0x0110f024 */
int32_t file_path_check_name(const uint16_t *name, uint16_t *out); /* 0x0110f2ac */
int32_t file_path_locate(uint8_t *volume, const uint16_t *path, struct fs_location *location, uint32_t count, uint32_t extra, void *entry, void *block); /* 0x0110f648 */
int32_t file_entry_write_set(uint8_t *volume, const uint16_t *path, uint8_t *entry, struct fs_chain *chain, uint32_t *count_out, uint32_t *extra_out, uint32_t mode); /* 0x0110f968 */
int32_t file_chain_free(uint8_t *volume, struct fs_chain *chain); /* 0x0110fa38 */
int32_t file_chain_refresh(uint8_t *volume, uint8_t *file, uint64_t time_stamp); /* 0x0110fad4 */
int32_t file_chain_probe_last(uint8_t *volume, uint8_t *file, uint64_t time_stamp); /* 0x0110fc40 */
int32_t fat_chain_release_clusters(uint8_t *volume, uint32_t first, uint32_t clusters); /* 0x011101e0 */
int32_t fat_chain_release_range(uint8_t *volume, uint32_t clusters, uint32_t second, uint32_t first); /* 0x0111029c */
int32_t file_handle_flush(uint32_t handle, uint64_t time_stamp); /* 0x01110da8 */
int32_t volume_file_records_sync_except(uint32_t handle, uint32_t except_id, uint64_t arg); /* 0x01110e48 */
int32_t volume_file_record_sync(uint32_t handle, uint64_t arg); /* 0x01110f48 */
int32_t volume_work_area_set(uint32_t volume_number, const uint64_t *area); /* 0x0111113c */
int32_t volume_work_area_clear(uint32_t volume_number, uint32_t reset); /* 0x01111220 */
void volume_file_record_prepare_offset(uint32_t handle, uint64_t offset); /* 0x01111ac4 */
int32_t fat_entry_info_get(const void *path, uint8_t *info, const void *name); /* 0x01111b2c */
int32_t volume_dir_next_entry(uint32_t record_number, uint16_t *name, uint8_t *position, uint8_t *entry_copy); /* 0x01111e0c */
int32_t fat_volume_option_set(uint32_t volume_number, uint32_t mode, const uint32_t *value); /* 0x011129f8 */
int32_t fat_file_open(const void *path, uint32_t mode, const void *name); /* 0x01112da0 */
int32_t fat_entry_attributes_set(const void *path, uint32_t attributes, const void *name); /* 0x011133dc */
int32_t file_set_information(const uint16_t *path, const uint8_t *info, const void *name_context); /* 0x01113554 */
int32_t directory_remove(const uint16_t *path, const void *name_context); /* 0x01113b50 */
int32_t file_delete(const uint16_t *path, const void *name_context); /* 0x01113da4 */
int32_t file_rename_by_name(const uint16_t *path, const uint16_t *name, const void *name_context); /* 0x01113f7c */
int32_t file_rename(const uint16_t *old_path, const uint16_t *new_path, const void *name_context); /* 0x0111407c */
int32_t file_truncate(const uint16_t *path, uint64_t length, uint32_t mode, const void *name_context); /* 0x0111418c */
int32_t file_cut_range(const uint16_t *path, const uint16_t *new_path, uint64_t offset, uint64_t length, const void *name_context, uint64_t time); /* 0x011144ec */
int32_t file_concatenate(const uint16_t *path, const uint16_t *second_path, const void *name_context); /* 0x01114ccc */
int32_t volume_label_set(uint32_t kind, const char *label, const uint32_t *time); /* 0x011150dc */
int32_t file_concatenate_handles(uint32_t destination, uint32_t source); /* 0x0111586c */
int32_t file_handle_commit_release(uint32_t handle); /* 0x01115e7c */
int32_t file_handle_shrink(uint32_t handle, uint64_t new_size); /* 0x01115f84 */
void file_path_record_value(const uint16_t *path, uint32_t *value); /* 0x011162a8 */
void fat_date_time_unpack(const uint16_t *date, const uint16_t *time, uint16_t *out); /* 0x01116560 */
uint8_t *volume_by_device_kind(int32_t kind); /* 0x0111a30c */
int32_t volume_table_init(uint8_t *area, uint64_t size); /* 0x0111a438 */
void volume_reset(uint8_t *volume); /* 0x0111a550 */
int32_t fs_request_status_set(uint32_t *record, int32_t status); /* 0x0111a9ac */
int32_t file_tell_request(const uint32_t *handle, uint64_t *position, uint32_t *status); /* 0x0111b874 */
void directory_create_request(uint32_t drive, const uint8_t *path_argument, uint32_t time, const struct work_area_record *work_area, uint32_t *status); /* 0x0111c7f8 */
int32_t fat_short_name_display(const uint8_t *short_name, uint16_t *out, uint8_t case_flags); /* 0x0111dd60 */
uint32_t utf16_string_hash(const uint16_t *name); /* 0x0111dee0 */
int32_t volume_region_flush(uint8_t *volume, uint32_t kind, uint8_t *region, uint32_t mode); /* 0x0111eb34 */
int32_t fat_cluster_transfer(uint8_t *volume, uint32_t unit, void *region, uint32_t direction, uint32_t cluster, uint32_t offset, uint32_t length, void *buffer); /* 0x0111f904 */
int32_t fat_chain_run_length(uint8_t *volume, uint32_t start_cluster, uint32_t max_clusters, uint32_t *run_length, uint32_t *next_value); /* 0x0111fbbc */
int32_t fat_chain_write_all_fats(uint8_t *volume, uint32_t first, uint32_t count, uint32_t kind, uint32_t last_value); /* 0x0112002c */
int32_t fat_directory_entries_write(uint8_t *volume, uint32_t root_start, uint32_t index, uint32_t count, uint8_t *entries); /* 0x011203ac */
int64_t utf16_string_length(const uint16_t *string); /* 0x01120760 */
int32_t fat_name_compare(const uint16_t *first, const uint16_t *second); /* 0x01120874 */
int32_t fat_name_compare_n(const uint16_t *first, const uint16_t *second, uint64_t count); /* 0x01120914 */
int32_t string_widen_to_utf16(const uint8_t *source, uint8_t *destination, int32_t limit, uint32_t *consumed); /* 0x01120b78 */
int32_t string_narrow_from_utf16(const uint8_t *source, uint8_t *destination, int32_t limit, uint32_t *produced); /* 0x01120d8c */
int32_t fat_volume_check(uint32_t volume); /* 0x01120f48 */
int32_t fat_path_open(uint32_t volume, const uint8_t *path, uint32_t flags, uint32_t mode, uint32_t *out); /* 0x011211f4 */
int32_t file_read_request(int32_t handle, uint32_t count, void *buffer, uint32_t *transferred); /* 0x011213f4 */
int32_t file_write_request(int32_t handle, uint32_t count, const void *buffer, uint32_t *transferred); /* 0x01121498 */
int32_t file_seek_request(int32_t handle, int64_t offset, uint32_t origin, uint64_t *position); /* 0x0112153c */
int32_t fat_path_query(uint32_t volume, const uint8_t *path, void *arg2, uint32_t mode); /* 0x0112166c */
void fat_path_query_mode(uint32_t volume, const uint8_t *path, int32_t mode); /* 0x01121838 */
uint32_t storage_buffer_region_init(void); /* 0x011222ec */
void volume_geometry_record(int32_t index); /* 0x0112236c */
int32_t fat_path_open_mode(const uint8_t *path, uint32_t mode, uint32_t *out); /* 0x01122a30 */
uint32_t storage_record_check(const uint8_t *record); /* 0x01122c20 */
uint32_t storage_record_pair_check(const uint8_t *record_a, const uint8_t *record_b); /* 0x01122c84 */
uint32_t storage_record_apply(const uint8_t *record, uint64_t argument); /* 0x01122d30 */
uint32_t storage_drive_control(uint32_t drive, uint32_t command, void *argument); /* 0x01122dac */
int32_t storage_send_request_packet(int32_t slot, uint8_t source_task, uint16_t command, uint32_t length, const void *payload); /* 0x0112345c */
uint32_t storage_path_matches_mode(const char *path, uint32_t mode); /* 0x011234ac */
void storage_drives_init(void); /* 0x011234f0 */
void storage_drives_notify_and_wait(void); /* 0x0112356c */
uint32_t storage_file_open_request(uint32_t path_kind, const char *path, uint32_t mode, void *callback, uint32_t *handle); /* 0x011237c4 */
uint32_t storage_file_information_request(const char *path, void *callback, void *record); /* 0x01123c78 */
int32_t storage_file_request_139d(uint32_t kind, const char *path, uint32_t flags); /* 0x01123e44 */
int32_t storage_file_request_139d_flagged(uint32_t kind, const char *path, uint32_t flags); /* 0x01123fac */
int32_t storage_drive_request_139f(int32_t drive, const char *path); /* 0x01124118 */
int32_t storage_file_request_13a0(uint32_t kind, const char *path); /* 0x01124228 */
int32_t storage_drive_request_13a1(const char *path); /* 0x011243b0 */
int32_t storage_path_out_request_13a2(const char *path, void *out); /* 0x011244ec */
int32_t storage_record_request_13a3(uint32_t selector, void *record); /* 0x01124640 */
uint32_t storage_handle_request(uint32_t handle); /* 0x01124748 */
int32_t storage_file_request_13a5(uint32_t kind, const char *path); /* 0x01124830 */
uint32_t storage_request_write_whole(const char *path, const void *buffer, uint32_t size, void *callback, void *argument); /* 0x01124984 */
uint32_t storage_request_read(uint32_t mode, void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x01124bc8 */
uint32_t storage_request_write(uint32_t mode, void *buffer, uint32_t size, uint32_t handle, void *callback, uint32_t *count); /* 0x01124df8 */
int32_t storage_file_seek_request_13a9(uint32_t kind, uint32_t handle, uint64_t offset, uint32_t whence, void *callback); /* 0x01125024 */
int32_t storage_path_out_request_13aa(const char *path, void *out); /* 0x011251e8 */
int32_t storage_path_pair_request_13ab(const char *first_path, const char *second_path); /* 0x01125334 */
uint32_t storage_request_open(uint32_t mode, uint32_t id, uintptr_t completion_entry, uintptr_t validation_entry); /* 0x011254c0 */
uint32_t storage_request_close(uint32_t mode, uint32_t handle, void *callback, void *argument); /* 0x01125668 */
void storage_request_run(struct storage_request_run *request); /* 0x01125b00 */
void storage_request_store_info(uint32_t id); /* 0x01125d6c */
void storage_request_dispatch(struct storage_request_dispatch *request); /* 0x01125dcc */
void storage_request_check_then_store(struct storage_request_status *request); /* 0x01125f14 */
void storage_request_compare_then_store(struct storage_request_pair *request); /* 0x01125f7c */
void storage_request_apply_then_store(struct storage_request_argument *request); /* 0x01125fdc */
uint32_t storage_path_select(const uint8_t *path, int32_t mode); /* 0x01126114 */
void storage_entry_resolve_and_store(struct storage_entry_resolve *entry); /* 0x011262b4 */
uint32_t storage_volume_update(int32_t volume, int32_t mode); /* 0x011264c8 */
void storage_request_resolve_then_store(struct storage_request_resolve *request); /* 0x01126558 */
void storage_name_poll(int32_t drive, uint32_t mode, const char *name); /* 0x011265d0 */
void storage_request_dispatch_check(struct storage_request_check *request); /* 0x01126e64 */
void storage_drive_service_create(int32_t index); /* 0x011276b8 */
void storage_volume_update_if_valid(int32_t drive, uint32_t mode); /* 0x01127e70 */
uint32_t file_handle_path_get(uint32_t handle, char *out_path); /* 0x01128130 */
void dcf_numbering_init(void); /* 0x011291ac */
void dcf_numbering_word_set(uint32_t value); /* 0x011292b4 */
void dcf_folder_suffix_set(const char *suffix); /* 0x011292f8 */
void dcf_file_prefix_set(const char *prefix); /* 0x0112934c */
int32_t volume_path_lookup(int32_t volume_id, const char *file_prefix, char *path); /* 0x0112a620 */
int32_t volume_remaining_file_count(int32_t volume_id, uint32_t *out); /* 0x0112a848 */
void storage_state_init(void); /* 0x0112abb4 */
uint32_t storage_callback_register(void *callback, uint32_t *slot_number, uint32_t *states); /* 0x0112ac1c */
uint32_t volume_callback_unregister(uint32_t id); /* 0x0112acec */
void volume_callbacks_notify(uint32_t volume); /* 0x0112ad48 */
void volume_status_set(int32_t volume, uint32_t status); /* 0x0112ae18 */
void storage_media_monitor_task_create(void); /* 0x0112aebc */
void storage_media_monitor_task_stop(void); /* 0x0112af10 */
uint32_t volume_state_by_index(uint32_t volume); /* 0x0112b084 */
void storage_play_tasks_create(void); /* 0x0112be48 */
void storage_play_tasks_stop(void); /* 0x0112bf4c */
uint32_t storage_path_volume_status_clear(const char *path); /* 0x0112c1c0 */
uint32_t storage_notify_request(int32_t id, void *first, void *second); /* 0x0112c6b0 */
uint32_t storage_play_request_1392(const char *path, uint64_t callback, uint64_t argument); /* 0x0112c8bc */
uint32_t storage_play_request_1393(const char *path, uint32_t value, uint64_t callback, uint64_t argument); /* 0x0112ca24 */
uint32_t storage_play_request_1395(const char *path, uint32_t value, uint64_t field_38, uint64_t field_40); /* 0x0112cc90 */
uint32_t dcf_name_chars_valid(const char *text, int32_t length); /* 0x0112fb60 */
uint16_t dcf_decimal_parse(const char *text, int16_t length); /* 0x0112fbd0 */
uint32_t dcf_directory_name_valid(const char *name); /* 0x0112fc40 */
uint32_t dcf_file_name_valid(const char *name); /* 0x0112fc88 */
uint32_t storage_file_validate_path(uint32_t kind, const char *path); /* 0x0112fcd8 */
uint32_t storage_level_set(int32_t id, uint32_t slot, uint32_t level, uint32_t row); /* 0x01130174 */
uint32_t storage_task_word_get(int32_t drive, uint32_t kind); /* 0x011302d0 */
uint32_t file_layer_finish_b(uint32_t status); /* 0x01130344 */
int32_t storage_drive_index_by_number(uint32_t number); /* 0x01130618 */
void storage_fat_date_time_from_text(const char *text, uint16_t *date_out, uint16_t *time_out); /* 0x01130730 */
uint32_t storage_fat_date_time_to_text(uint16_t date, uint16_t time, char *text); /* 0x01130810 */
uint32_t file_information_from_record(const uint8_t *record, uint8_t *information); /* 0x011309a8 */
void storage_extension_copy(const char *name, char *extension); /* 0x01130a1c */
uint32_t storage_extension_kind_get(const char *text, uint32_t *kind); /* 0x01130a6c */
uint32_t record_ring_append(int32_t ring_id, const void *record); /* 0x01130e48 */
uint32_t record_ring_peek_oldest(int32_t ring_id, void *record); /* 0x01130f10 */
int32_t storage_cache_ring_push(int32_t index, const void *record); /* 0x01131550 */
int32_t storage_cache_ring_peek(int32_t index, void *record); /* 0x01131610 */
void storage_cache_tasks_create(void); /* 0x01131750 */
void storage_cache_tasks_stop(void); /* 0x01131820 */
void storage_cache_sum_rounded_sizes(uint32_t index, uint32_t unit_size, uint64_t *total); /* 0x0113189c */
uint32_t storage_request_cache_138b(const char *path, const void *buffer, int32_t count, uint64_t arg3, uint64_t arg4, uint32_t arg5); /* 0x01131bc8 */
void storage_request_cache_138d(int32_t drive, uint32_t word0, uint32_t word1, uint32_t word2, uint32_t word3); /* 0x011323c4 */
void storage_cache_record_submit(const uint8_t *selector, uint32_t handle, uint32_t flag); /* 0x01132450 */
uint32_t storage_cache_context_active(int32_t drive); /* 0x011334b0 */
uint32_t ui_setting_set_current_profile_value_forward(uint32_t key, uint32_t value, uint32_t arg2); /* 0x011335c4 */
uint32_t ui_setting_set_value_category_7_bank_1_forward(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x011335d8 */
uint32_t ui_setting_get_current_profile_value_forward(uint32_t key, uint32_t index); /* 0x011335ec */
uint32_t ui_setting_get_current_profile_default_forward(uint32_t arg0); /* 0x01133600 */
void ui_backup_get_setting_text_forward(uint32_t id, void *text, uint32_t size, uint32_t arg3); /* 0x01133628 */
void ui_profile_setting_write_forward(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4); /* 0x011336dc */
uint32_t ui_profile_setting_read_forward(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4); /* 0x011336f0 */
uint32_t ui_profile_setting_read_mode_bank_forward(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x01133774 */
uint32_t ui_profile_bank_flag(void); /* 0x01133818 */
uint32_t ui_profile_setting_read_with_bank_flag(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x011338ac */
void ui_profile_setting_blob_read_with_bank_flag(uint32_t id, void *text, uint32_t size, uint32_t arg3, uint32_t selector); /* 0x01133944 */
uint32_t ui_menu_root_id(uint32_t id); /* 0x01133b54 */
uint32_t ui_menu_report_table_1_wanted(uint32_t menu_id, uint32_t setting_id, uint32_t key, const struct UiScreen *parent, const struct UiScreen *child); /* 0x01133ba8 */
uint32_t ui_menu_report_table_select(void); /* 0x011343c4 */
uint32_t ui_menu_chain_has_id(uint32_t id); /* 0x01134470 */
void ui_menu_report_table_read(uint32_t id, uint32_t table, void *out); /* 0x011344a8 */
uint32_t ui_menu_report_table_clear(uint32_t id, uint32_t table); /* 0x0113463c */
void ui_menu_navigation_reset(void); /* 0x011346f0 */
uint32_t menu_cursor_saved_selection_get(uint32_t arg0); /* 0x011349d8 */
void menu_cursor_saved_selection_set(uint32_t arg0, uint32_t arg1); /* 0x011349ec */
uint32_t ui_state_word_read(void); /* 0x01134a00 */
uint32_t ui_menu_node_field_0c(void); /* 0x01134b98 */
uint32_t menu_cursor_row_read(void); /* 0x01134c04 */
uint32_t ui_menu_ancestor_row_index(const struct ui_menu_node *node); /* 0x01134c88 */
uint32_t ui_menu_ancestor_row_key(const struct ui_menu_node *node); /* 0x01134de8 */
uint32_t ui_menu_collect_current_report(struct ui_menu_report *report); /* 0x01134e90 */
void ui_menu_snapshot_current_report(uint32_t slot); /* 0x01134ff8 */
uint32_t ui_menu_get_report_result(void); /* 0x01135088 */
uint32_t ui_menu_get_current_node_first(void); /* 0x011350b4 */
uint32_t ui_menu_get_current_node_kind(void); /* 0x011350e0 */
uint32_t ui_menu_get_current_node_code(void); /* 0x0113510c */
uint32_t ui_menu_get_report_row_key(void); /* 0x01135138 */
uint32_t ui_menu_get_report_marker_key(void); /* 0x01135164 */
uint32_t ui_menu_get_report_field_0c(void); /* 0x01135190 */
uint32_t ui_menu_get_report_field_10(void); /* 0x011351bc */
uint32_t ui_menu_get_report_page_number(void); /* 0x011351e8 */
uint32_t ui_menu_get_report_cursor_30(void); /* 0x01135214 */
int32_t uicom_map_setting_code(uint32_t id, int32_t key, uint32_t key_column, uint32_t result_column); /* 0x01135930 */
uint32_t ui_setting_lookup_code_succeeded_forward(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x01135944 */
int32_t processing_mode_code_default_4(uint32_t mode); /* 0x011359a8 */
int32_t processing_mode_code_fixed_modes_only(uint32_t mode); /* 0x011359f8 */
int32_t processing_mode_pair_code(uint32_t mode, int32_t fallback); /* 0x01135a48 */
uint32_t uicom_svc_setp2dsckeyword_continue_setp(uint32_t id); /* 0x01135aa0 */
uint32_t uicom_svc_setp2setpsize_pixel(void); /* 0x01135b48 */
void ui_menu_decode_value_kind(uint32_t value, uint32_t *kind_out, uint32_t *value_out); /* 0x01135d90 */
void processing_code_pair_by_value(uint32_t value, uint8_t *code_a, uint8_t *code_b); /* 0x01135e38 */
uint32_t processing_byte_pair_class(uint32_t a, uint32_t b); /* 0x01135ea4 */
uint32_t uicom_svc_composite_setp_through_prev(uint32_t first, uint32_t second); /* 0x011361ac */
uint32_t uicom_svc_get_disp_setp(uint32_t selector, uint32_t flag); /* 0x01136230 */
uint32_t uicom_svc_setpsetmax2setp_iso(void); /* 0x011362c4 */
uint32_t ui_menu_code_for_setting_753(uint32_t value); /* 0x011363ac */
uint32_t processing_setting_id_by_triple(uint32_t a, uint32_t b, uint32_t c); /* 0x011363e8 */
uint32_t ui_setting_id_by_mode_a39(uint32_t mode); /* 0x0113648c */
uint32_t ui_setting_id_by_mode_word_89f(uint32_t flag); /* 0x011366bc */
uint32_t ui_setting_id_for_variant_2d(uint32_t variant, uint32_t id); /* 0x01136934 */
uint32_t ui_setting_slot_key(uint32_t slot); /* 0x01136df0 */
uint32_t ui_setting_key_for_index(uint32_t base, uint32_t index); /* 0x01136f48 */
uint32_t ui_setting_id_with_index(uint32_t id, uint32_t index); /* 0x011376d4 */
uint32_t ui_setting_id_with_index_b(uint32_t id, uint32_t index); /* 0x01138f54 */
uint32_t uicom_record_mode_uses_preference(uint32_t mode); /* 0x01139e68 */
uint32_t uicom_svc_get_recinput_recpreferopt(uint32_t mode, uint32_t preference); /* 0x01139e94 */
uint32_t ui_setting_code_table_key_status(uint32_t key); /* 0x0113a044 */
uint32_t ui_setting_code_table_setting_for_key(uint32_t key); /* 0x0113a0bc */
uint32_t ui_setting_mode_value_by_variant(uint32_t code); /* 0x0113a18c */
void ui_setting_code_table_reset_settings_at_28(void); /* 0x0113a578 */
void ui_setting_reset_b32_if_3(void); /* 0x0113a5f8 */
uint32_t setting_value_is_available(uint32_t mode, uint32_t key, int32_t value); /* 0x0113a640 */
uint32_t ui_setting_value_flagged_for_mode_forward(uint32_t arg0, uint32_t arg1); /* 0x0113a654 */
const char *ui_name_boolean(int32_t value); /* 0x01141a74 */
const char *ui_name_sys_bt_state(int32_t value); /* 0x01141c48 */
const char *ui_name_sys_wlan_state(int32_t value); /* 0x01141ca8 */
const char *ui_name_sys_transfer_state(int32_t value); /* 0x01141d1c */
const char *ui_name_mode_record(int32_t value); /* 0x01141ee0 */
const char *ui_name_mode_record_func_option(int32_t value); /* 0x01142710 */
const char *ui_name_mode_sr_auto(int32_t value); /* 0x01142770 */
const char *ui_name_mode_continuous(int32_t value); /* 0x011427a8 */
uint64_t ui_name_mode_single(uint32_t arg0); /* 0x011428d0 */
const char *ui_name_mode_macro(int32_t value); /* 0x01142908 */
const char *ui_name_mode_photometry(int32_t value); /* 0x01142954 */
const char *ui_name_mode_wb(int32_t value); /* 0x011429b4 */
const char *ui_name_mode_wb_com(int32_t value); /* 0x01142adc */
const char *ui_name_mode_focus(int32_t value); /* 0x01142c68 */
const char *ui_name_mode_pixel(int32_t value); /* 0x01142d40 */
const char *ui_name_mode_quality(int32_t value); /* 0x01143084 */
const char *ui_name_mode_ccdraw(int32_t value); /* 0x011431e4 */
const char *ui_name_mode_compress(uint32_t value); /* 0x01143230 */
const char *ui_name_mode_sharpness(int32_t value); /* 0x011432b4 */
const char *ui_name_mode_bracket_iso(int32_t value); /* 0x01143378 */
const char *ui_name_mode_bracket_wb(int32_t value); /* 0x011433d8 */
const char *ui_name_mode_saturation(int32_t value); /* 0x01143424 */
const char *ui_name_mode_contrast(int32_t value); /* 0x01143470 */
const char *ui_name_mode_iso(int32_t value); /* 0x011434e4 */
const char *ui_name_mode_fsim(int32_t value); /* 0x011437c4 */
const char *ui_name_mode_drange(int32_t value); /* 0x011439a0 */
const char *ui_name_mode_color(int32_t value); /* 0x01143a28 */
const char *ui_name_mode_through_exp_prev(int32_t value); /* 0x01144678 */
const char *ui_name_mode_through_wb_prev(int32_t value); /* 0x011446b0 */
const char *ui_name_mode_multi_expo(int32_t value); /* 0x01144720 */
const char *ui_name_mode_shutter_speed(int32_t value); /* 0x01144758 */
uint64_t ui_name_mode_shutter_control(uint32_t arg0); /* 0x011448a8 */
const char *ui_name_mode_shutter(int32_t value); /* 0x011448e0 */
const char *ui_name_af_area_pattern(int32_t value); /* 0x011449f0 */
const char *ui_name_mode_pre_af(int32_t value); /* 0x0114697c */
const char *ui_name_mode_af_ex_target(int32_t value); /* 0x011469b4 */
const char *ui_name_mode_af_ex_speed(uint32_t value); /* 0x01146a28 */
const char *ui_name_mode_af_ex_zone_prio(uint32_t value); /* 0x01146a74 */
const char *ui_name_mode_pc_control(int32_t value); /* 0x01146be4 */
const char *ui_name_mode_disp(int32_t value); /* 0x01146c1c */
const char *ui_name_mode_ovf_eco_power(int32_t value); /* 0x01146db4 */
const char *ui_name_mode_lens_eco_power(int32_t value); /* 0x01146dec */
const char *ui_name_mode_fps(int32_t value); /* 0x01146e24 */
const char *ui_name_mode_menu_display(int32_t value); /* 0x01146f88 */
const char *ui_name_mode_histogram(int32_t value); /* 0x01146fc0 */
const char *ui_name_mode_pinp(int32_t value); /* 0x01146ff8 */
const char *ui_name_mode_lcd_gain(int32_t value); /* 0x01147030 */
const char *ui_name_mode_lcdevf(int32_t value); /* 0x01147068 */
const char *ui_name_mode_avout(int32_t value); /* 0x011470c8 */
const char *ui_name_lens_barrier(int32_t value); /* 0x01147100 */
const char *ui_name_mode_shutter_volume(int32_t value); /* 0x01147138 */
const char *ui_name_mode_shutter_sound(int32_t value); /* 0x01147198 */
const char *ui_name_mode_afassist_led(int32_t value); /* 0x011471e4 */
const char *ui_name_mode_adapt_ring(int32_t value); /* 0x0114721c */
const char *ui_name_mode_zoom_pos_mem(int32_t value); /* 0x01147254 */
const char *ui_name_mode_blurring_correct(int32_t value); /* 0x0114728c */
uint64_t ui_name_mode_blurring_strength(uint32_t arg0); /* 0x01147328 */
const char *ui_name_mode_move_detect(int32_t value); /* 0x01147360 */
const char *ui_name_mode_ele_blurring_correct(int32_t value); /* 0x01147398 */
const char *ui_name_mode_enhanced_mod(int32_t value); /* 0x011473d0 */
const char *ui_name_mode_jpeg_inner_jpeg(int32_t value); /* 0x01147408 */
const char *ui_name_mode_selftimer(int32_t value); /* 0x01147440 */
const char *ui_name_lcd_brightness(int32_t value); /* 0x01147504 */
const char *ui_name_mode_reflection(int32_t value); /* 0x0114753c */
const char *ui_name_mode_cont_af_chase(int32_t value); /* 0x01147574 */
const char *ui_name_mode_blurring_correct_prev(int32_t value); /* 0x011475ac */
const char *ui_name_mode_nr(int32_t value); /* 0x011475e4 */
const char *ui_name_mode_turning_angle(int32_t value); /* 0x011476a8 */
const char *ui_name_mode_turning_direction(int32_t value); /* 0x01147708 */
const char *ui_name_mode_gps(int32_t value); /* 0x01147754 */
const char *ui_name_mode_gps_log(int32_t value); /* 0x0114778c */
const char *ui_name_mode_rec_fps(int32_t value); /* 0x011477b0 */
const char *ui_name_mode_cont_num(int32_t value); /* 0x0114793c */
const char *ui_name_mode_rec_highlight(uint32_t value); /* 0x01147b88 */
const char *ui_name_mode_rec_shadow(uint32_t value); /* 0x01147cec */
const char *ui_name_mode_colorspace(int32_t value); /* 0x01147e50 */
const char *ui_name_mode_kb_correct(int32_t value); /* 0x01147e88 */
const char *ui_name_mode_grain(uint32_t value); /* 0x01147ec0 */
uint64_t ui_name_mode_grain_size(uint32_t arg0); /* 0x01147f0c */
const char *ui_name_mode_super_resolution_zoom(int32_t value); /* 0x01147f7c */
const char *ui_name_mode_super_resolution_quality(int32_t value); /* 0x01147fb4 */
const char *ui_name_mode_water_proof(int32_t value); /* 0x01147fec */
const char *ui_name_mode_super_resolution_zoom_step(uint32_t value); /* 0x01148024 */
const char *ui_name_mode_advfilter(int32_t value); /* 0x01148070 */
const char *ui_name_mode_standby(int32_t value); /* 0x01148198 */
const char *ui_name_mode_manner(int32_t value); /* 0x01148230 */
const char *ui_name_mode_mf_assist_type(int32_t value); /* 0x01148268 */
uint64_t ui_name_mode_mf_assist_split(uint32_t arg0); /* 0x011482dc */
const char *ui_name_mode_mf_assist_peaking_strength(int32_t value); /* 0x01148314 */
const char *ui_name_mode_mf_assist_peaking_color(int32_t value); /* 0x0114834c */
const char *ui_name_mode_performance(int32_t value); /* 0x01148398 */
const char *ui_name_mode_performance_mode(int32_t value); /* 0x011483e4 */
const char *ui_name_mode_quick_init(int32_t value); /* 0x01148458 */
const char *ui_name_mode_eye_sensor(int32_t value); /* 0x01148490 */
uint64_t ui_name_mode_use_battery_number(uint32_t arg0); /* 0x011484c8 */
uint64_t ui_name_mode_battery_attached(uint32_t arg0); /* 0x0114854c */
const char *ui_name_mode_leq(int32_t value); /* 0x01148584 */
uint64_t ui_name_rec_movie_crop_mode(uint32_t arg0); /* 0x01148608 */
uint64_t ui_name_mode_time_nr(uint32_t arg0); /* 0x01148640 */
uint64_t ui_name_mode_timecode_countup(uint32_t arg0); /* 0x01148678 */
uint64_t ui_name_mode_timecode_dropframe(uint32_t arg0); /* 0x011486b0 */
uint64_t ui_name_mode_timecode_hdmi(uint32_t arg0); /* 0x011486e8 */
uint64_t ui_name_rec_movie_range(uint32_t arg0); /* 0x01148720 */
const char *ui_name_mode_movie_rec_volume(int32_t value); /* 0x01148758 */
const char *ui_name_mode_lens(int32_t value); /* 0x011487b8 */
const char *ui_name_mode_aperture_ring(int32_t value); /* 0x011487f0 */
const char *ui_name_mode_manual_zoom(int32_t value); /* 0x01148828 */
const char *ui_name_mode_lens_conv_setting(int32_t value); /* 0x011488c0 */
const char *ui_name_mode_rec_nd_filter(int32_t value); /* 0x0114890c */
const char *ui_name_mode_lens_adpt(int32_t value); /* 0x01148930 */
const char *ui_name_mode_lens_dist(int32_t value); /* 0x01148990 */
const char *ui_name_mode_lens_blurring_kind(int32_t value); /* 0x01148a2c */
const char *ui_name_mode_lens_ois_mode(int32_t value); /* 0x01148a64 */
const char *ui_name_mode_media_write(int32_t value); /* 0x01148fe4 */
const char *ui_name_mode_live_view(int32_t value); /* 0x01149044 */
uint64_t ui_name_mode_live_view_drawblack(uint32_t arg0); /* 0x011490c8 */
uint64_t ui_name_mode_live_view_type(uint32_t arg0); /* 0x01149100 */
const char *ui_name_mode_finder_zoom(int32_t value); /* 0x01149138 */
uint64_t ui_name_mode_dual_slot(uint32_t arg0); /* 0x011491b8 */
uint64_t ui_name_mode_s1_ae_lock(uint32_t arg0); /* 0x011491f0 */
uint64_t ui_name_mode_s1_af_search(uint32_t arg0); /* 0x01149214 */
const char *ui_name_mode_shadowing(uint32_t value); /* 0x01149270 */
uint64_t ui_name_mode_lcd(uint32_t arg0); /* 0x01149340 */
const char *ui_name_mode_flicker_less(uint32_t value); /* 0x011493e8 */
uint64_t ui_name_mode_hifreq_flkless(uint32_t arg0); /* 0x01149434 */
const char *ui_name_mode_black_tone(int32_t value); /* 0x0114946c */
uint64_t ui_name_rec_crop_mode(uint32_t arg0); /* 0x01149ac8 */
const char *ui_name_mode_clarity(int32_t value); /* 0x01149b38 */
const char *ui_name_mode_multi_expo_setting(int32_t value); /* 0x01149c24 */
const char *ui_name_mode_bracket(int32_t value); /* 0x01149de8 */
const char *ui_name_mode_release_focus_priority(int32_t value); /* 0x0114a1ec */
const char *ui_name_setup_item_id(int32_t id); /* 0x0114bdac */
const char *ui_name_batt_sts(int32_t value); /* 0x0115d8dc */
const char *ui_name_ui_init(int32_t value); /* 0x0115d9c8 */
const char *ui_key_debug_name(int32_t value); /* 0x0115dc40 */
const char *ui_name_ui_red_eye_status(int32_t value); /* 0x01161ba0 */
const char *ui_name_ui_repeat(int32_t value); /* 0x01161c14 */
uint64_t ui_name_ui_evflcd_ctl(uint32_t arg0); /* 0x01161cd8 */
const char *ui_name_focus_control(int32_t value); /* 0x01161df0 */
const char *ui_name_ui_rec_status(int32_t value); /* 0x011621bc */
const char *ui_name_ui_rec_mode_dial(int32_t value); /* 0x01162320 */
const char *ui_name_ui_rec_exposure_setting(int32_t value); /* 0x01162634 */
const char *ui_name_ui_rec_preact(int32_t value); /* 0x0116267c */
const char *ui_name_rec_pre_shoot_status(int32_t value); /* 0x01162774 */
const char *ui_name_ui_setting_id(int32_t value); /* 0x011627c0 */
const char *ui_name_ui_rec_gps_power_search(int32_t value); /* 0x011630c8 */
const char *ui_name_ui_af_status(int32_t value); /* 0x011630ec */
const char *ui_name_ui_ret(int32_t value); /* 0x011634e0 */
uint64_t ui_name_mode_act(uint32_t arg0); /* 0x01164bdc */
const char *ui_name_hs_movie_mode(int32_t value); /* 0x01164d80 */
const char *ui_name_hs_movie_pixel(int32_t value); /* 0x01164e08 */
const char *ui_name_movie_aspect(int32_t value); /* 0x01164ea4 */
const char *ui_name_hs_movie_fps_rec(int32_t value); /* 0x01164f2c */
const char *ui_name_hs_movie_fps_play(int32_t value); /* 0x01164fc8 */
const char *ui_name_movie_af_tracking(int32_t value); /* 0x01165710 */
const char *ui_name_ui_play_red_eye_zoom(int32_t value); /* 0x011658b4 */
const char *ui_name_frame_scene(int32_t value); /* 0x01165970 */
const char *ui_name_ui_play_pic_search(int32_t value); /* 0x01165cf0 */
const char *ui_name_bkup_play_dispmode(int32_t value); /* 0x01165dec */
const char *ui_name_ui_play_multi_select_func(int32_t value); /* 0x01165f44 */
const char *ui_name_ui_play_wlan_func(int32_t value); /* 0x0116661c */
const char *ui_name_ui_play_wlan_error_kind(int32_t value); /* 0x01166744 */
const char *ui_name_ui_play_pcsave_conn_kind(int32_t value); /* 0x011667f4 */
const char *ui_name_ui_play_wlan_wps_mode(int32_t value); /* 0x0116682c */
const char *ui_name_wifi_notify_remote(int32_t value); /* 0x01166864 */
const char *ui_name_menu_kind(int32_t value); /* 0x01166a90 */
const char *ui_name_ui_custom(int32_t value); /* 0x01169ddc */
const char *ui_name_backup_flash_pattern(int32_t value); /* 0x0116a054 */
const char *ui_name_ui_bg_transfer_guidance_powoff(int32_t value); /* 0x0116a6a8 */
const char *ui_name_bt_device_list(int32_t value); /* 0x0116a754 */
const char *ui_name_sys_ble_device_type(int32_t value); /* 0x0116a8e0 */
const char *ui_name_sys_sg_led(int32_t value); /* 0x0116a940 */
uint64_t ui_name_sys_shootinggrip_batt_sts(uint32_t arg0); /* 0x0116a98c */
uint64_t ui_name_sys_shootinggrip_lock_sts(uint32_t arg0); /* 0x0116a9b0 */
const char *ui_name_ui_sg_led_sts(uint32_t value); /* 0x0116a9d4 */
const char *ui_name_wifi_media_slot(int32_t value); /* 0x0116c4a4 */
const char *ui_name_network_process(int32_t value); /* 0x0116c6d4 */
const char *ui_name_network_func(int32_t value); /* 0x0116c720 */
const char *ui_name_network_errcode(int32_t value); /* 0x0116c844 */
uint64_t ui_name_ui_commgrip_micon_sts(uint32_t arg0); /* 0x0116c958 */
const char *ui_name_ui_test_connect_result(uint32_t value); /* 0x0116cb1c */
const char *ui_name_ui_lib_record_command(int32_t value); /* 0x0116cb68 */
const char *ui_name_frameio_connection_mode(int32_t value); /* 0x01170a9c */
const char *ui_name_ope_frameio(int32_t value); /* 0x01170b38 */
const char *ui_name_backup_language_id(int value); /* 0x01170fe8 */
const char *ui_name_batt_change(int32_t value); /* 0x011759b0 */
const char *ui_name_batt_index(int32_t value); /* 0x01175a10 */
uint64_t ui_name_mode_bracket_focus(uint32_t arg0); /* 0x01175d24 */
const char *ui_name_mode_flash_kind(int32_t value); /* 0x01175d5c */
const char *ui_name_mode_flash_model_no(int32_t value); /* 0x01175dbc */
const char *ui_name_rec_built_in_flash_popup(int32_t value); /* 0x01175e44 */
const char *ui_name_mode_flash_state(int32_t value); /* 0x01175e7c */
const char *ui_name_mode_ext_flash_master_group(int32_t value); /* 0x01175ec8 */
const char *ui_name_mode_flash_ttlmode(int32_t value); /* 0x01175f28 */
const char *ui_name_mode_fp_flash_sync(int32_t value); /* 0x01175f74 */
const char *ui_name_mode_ext_flash_dist(int32_t value); /* 0x01175fc0 */
const char *ui_name_mode_ext_flash_ttl_ratio(int32_t value); /* 0x0117600c */
uint64_t ui_name_mode_digital_zoom(uint32_t arg0); /* 0x01176120 */
const char *ui_name_mode_movie_record(int32_t value); /* 0x01176158 */
const char *ui_name_mode_flog_hlg_out(int32_t value); /* 0x011761cc */
const char *ui_name_mode_movie_codec(uint32_t value); /* 0x01176240 */
uint64_t ui_name_mode_movie_compress(uint32_t arg0); /* 0x011762c4 */
const char *ui_name_mode_movie_yc_format(int32_t value); /* 0x011762fc */
const char *ui_name_mode_prores_qualty(int32_t value); /* 0x0117635c */
uint64_t ui_name_mode_proxy_codec(uint32_t arg0); /* 0x0117646c */
const char *ui_name_mode_hdmi_video_out(int32_t value); /* 0x011764dc */
uint64_t ui_name_mode_rec_trigger(uint32_t arg0); /* 0x01176574 */
const char *ui_name_mode_hdmi_raw_out(uint32_t value); /* 0x011765ac */
uint64_t ui_name_mode_rec_sound_xlr(uint32_t arg0); /* 0x011765f8 */
uint64_t ui_name_mode_rec_sound_hdmi_source(uint32_t arg0); /* 0x01176668 */
uint64_t ui_name_mode_rec_sound_monitoring_source(uint32_t arg0); /* 0x011766a0 */
const char *ui_exe_name(int32_t value); /* 0x01178338 */
const char *ui_name_ui_comm_menu_usb_set_tether(int32_t value); /* 0x01187288 */
const char *ui_ftp_select_name(uint32_t index); /* 0x011872fc */
const char *ui_name_ui_ftp_proxy(int32_t value); /* 0x01187524 */
const char *ui_name_ui_ftp_passive_mode(int32_t value); /* 0x01187598 */
const char *ui_name_ui_ftp_dest_server_trust(int32_t value); /* 0x01187680 */
const char *ui_name_ui_ftp_save_dest(int32_t value); /* 0x011876f4 */
const char *ui_name_ui_ftp_same_filename(int32_t value); /* 0x01187768 */
const char *ui_name_ui_browser_remote_comm_method(int32_t value); /* 0x011877dc */
uint64_t ui_name_batt_therm_sts(uint32_t arg0); /* 0x01187a84 */
uint64_t ui_name_sys_mobile_com_apl(uint32_t arg0); /* 0x01187bb4 */
const char *ui_name_mode_flash_pattern(int32_t value); /* 0x01187c10 */
const char *ui_name_mode_flash_compensation(int32_t value); /* 0x01187cac */
const char *ui_name_ui_address_setting(int32_t value); /* 0x011885d4 */
const char *ui_name_backup_performance(int32_t value); /* 0x0118ad24 */
const char *ui_name_err(int32_t value); /* 0x0118f6e4 */
const char *ui_name_ui_evt(int value); /* 0x01190f1c */
const char *ui_name_ui_setp_kind(int32_t value); /* 0x0119362c */
const char *ui_name_ui_beep(int value); /* 0x01193704 */
const char *ui_name_ui_attr(int value); /* 0x0119387c */
const char *ui_name_ui_auto_change_factor(int value); /* 0x011938b4 */
const char *ui_name_exwifi_cmd(int32_t value); /* 0x011c73e8 */
const char *ui_name_rec_input_shutter(int32_t value); /* 0x011c9d44 */
const char *ui_name_ui_comm_menu_set_reg(int32_t value); /* 0x011d5ec8 */
const char *ui_name_ui_ap_setting(int32_t value); /* 0x011d62ac */
const char *ui_name_ui_ap_setting_manual(int32_t value); /* 0x011d6320 */
const char *ui_name_apl_msgid(int32_t value); /* 0x011d668c */
uint64_t ui_name_sys_req_bt_connection(uint32_t arg0); /* 0x011d6ba8 */
uint64_t ui_name_ft_net_cmd(uint32_t arg0); /* 0x011d6dc0 */
uint64_t ui_name_sys_ft_disconnect(uint32_t arg0); /* 0x011d6f60 */
uint64_t ui_name_rec_movie_caf_chase_cmd(uint32_t arg0); /* 0x011d7ed0 */
const char *ui_evtid_name(int32_t value); /* 0x011d7f08 */
const char *ui_name_key_state(int32_t value); /* 0x011d9270 */
const char *ui_name_uilib_msg(int32_t value); /* 0x011d9424 */
uint32_t ui_medium_is_second_slot(uint32_t medium); /* 0x011d9690 */
uint32_t ui_setting_default_pixel(void); /* 0x011da2f8 */
uint32_t ui_setting_category_fixup(uint32_t key, uint32_t category); /* 0x011da370 */
int32_t ui_write_backup_image(const void *buffer); /* 0x011da448 */
int32_t ui_write_backup_header(uint64_t param_1); /* 0x011da4b4 */
int32_t ui_write_backup_block(const void *buffer, uint32_t index); /* 0x011da500 */
int32_t ui_read_backup_header(void *buffer); /* 0x011da58c */
int32_t ui_read_backup_image(void *buffer); /* 0x011da5d8 */
int32_t ui_read_backup_block(void *buffer, uint32_t index); /* 0x011da628 */
void ui_setting_store_save_restore(uint32_t mode); /* 0x011da67c */
uint32_t ui_setting_key_listed_a(uint32_t value); /* 0x011da77c */
uint32_t ui_setting_key_listed_b(uint32_t value); /* 0x011da7b0 */
void ui_block_sets_copy_and_write_backup(void); /* 0x011da7e4 */
uint32_t ui_setting_write_blob_raw(uint32_t key, const char *buffer, uint32_t profile, uint32_t category, uint32_t bank); /* 0x011da8c4 */
uint32_t ui_setting_set_blob(uint32_t setting, void *buffer, uint32_t profile); /* 0x011e0ac0 */
void ui_setting_read_blob_raw(uint32_t key, char *buffer, uint32_t size, uint32_t profile, uint32_t use_default, uint32_t category, uint32_t bank); /* 0x011e0b5c */
uint32_t ui_setting_blob_differs(uint32_t key, uint32_t category_a, uint32_t profile_a, uint32_t category_b, uint32_t profile_b); /* 0x011e6984 */
void ui_backup_get_setting_text(uint32_t id, void *text, uint32_t size, uint32_t profile); /* 0x011e6a4c */
uint32_t ui_setting_default_language(void); /* 0x011e6ab0 */
uint32_t ui_setting_write_raw(uint32_t key, uint32_t value, uint32_t profile, uint32_t category, uint32_t bank); /* 0x011e6bf0 */
uint32_t ui_setting_set_current_profile_value(uint32_t key, uint32_t value, uint32_t profile); /* 0x012aa680 */
uint32_t ui_profile_setting_write_category_7_bank_1(uint32_t setting, uint32_t value, uint32_t profile); /* 0x012aa71c */
uint32_t ui_setting_read_raw(uint32_t key, uint32_t profile, uint32_t use_default, uint32_t category, uint32_t bank); /* 0x012aa788 */
uint32_t ui_setting_value_differs(uint32_t key, uint32_t category_a, uint32_t profile_a, uint32_t category_b, uint32_t profile_b); /* 0x012d6b3c */
uint32_t ui_profile_setting_read_mode_bank(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x012d6ba4 */
uint32_t ui_setting_get_current_profile_value(uint32_t key, uint32_t index); /* 0x012d6bc8 */
uint32_t ui_setting_get_current_profile_default(uint32_t arg0); /* 0x012d6e80 */
uint32_t ui_setting_get_mode_key_value_a(uint32_t selector); /* 0x012d6eb8 */
uint32_t ui_setting_get_mode_key_value_b(uint32_t selector); /* 0x012d6f4c */
uint32_t ui_setting_get_selected_71e(uint32_t mode); /* 0x012d6fe0 */
uint32_t ui_setting_set_selected_710(int32_t value); /* 0x012d7074 */
uint32_t ui_setting_set_selected_717(int32_t value); /* 0x012d7110 */
uint32_t ui_setting_set_selected_71e(int32_t value); /* 0x012d71ac */
void ui_setting_category_copy(uint32_t src_id, uint32_t dst_id, uint32_t use_default, uint32_t mode_code); /* 0x012d7248 */
int32_t ui_setting_write_text_blob_to_backup(const char *text); /* 0x012dc114 */
int32_t ui_read_backup_block_set(uint32_t set, uint32_t index); /* 0x012dc200 */
void ui_backup_import_image(const uint8_t *source, uint32_t size_code); /* 0x012dc25c */
void ui_read_scan_backup(void *buffer, uint32_t index); /* 0x012dc4ec */
void ui_write_scan_backup(void *buffer, uint32_t index); /* 0x012dc564 */
uint8_t *ui_setting_image_add_blocks_checksum(void); /* 0x012dc5cc */
void ui_backup_import_blocks(const uint8_t *source, uint32_t size_code); /* 0x012dc60c */
uint8_t *ui_setting_image_rebuild_checksum(void); /* 0x012e5b44 */
void ui_backup_import_image_apply_defaults(const uint8_t *source); /* 0x012e5bb0 */
uint32_t ui_backup_checksum_matches(uint8_t *image, uint32_t size_code); /* 0x012e5d9c */
void ui_read_backup_record_113dc(void *buffer); /* 0x012e5e84 */
int32_t ui_backup_record_113dc_blank(void); /* 0x012e5f64 */
void ui_backup_record_113dc_set(const void *text); /* 0x012e5fac */
int32_t ui_setting_set_blob_group(uint8_t *record, uint32_t profile); /* 0x012e5ff4 */
int32_t ui_setting_load_blob_group(uint8_t *record, uint32_t flag); /* 0x012e6058 */
void ui_setting_upgrade_defaults(void); /* 0x012e6130 */
void ui_blob_group_slot_set_72f(const void *source, uint32_t slot); /* 0x012e6510 */
void ui_blob_group_slot_set_735(const void *source, uint32_t slot); /* 0x012e6600 */
void ui_blob_group_slot_set_9f3(const void *source, uint32_t slot); /* 0x012e66f0 */
int32_t ui_setting_lookup_code(uint32_t id, int32_t key, uint32_t key_column, uint32_t result_column); /* 0x012e67ac */
uint32_t ui_setting_lookup_code_succeeded(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x012e68ec */
void ui_setting_layout_pair(uint32_t *code_out, uint32_t *size_out, uint32_t *offset_out, uint32_t flag); /* 0x012e6964 */
struct UiScreen *ui_menu_registry_lookup(uint32_t id); /* 0x012e6a84 */
uint32_t ui_setting_value_passes_primary_flags(uint32_t mode, uint32_t key, int32_t value); /* 0x012e6ac8 */
int32_t ui_setting_value_flagged_for_mode(uint32_t mode, uint32_t key); /* 0x012e6c50 */
uint32_t ui_setting_value_passes_secondary_flags(uint32_t mode, uint32_t key, int32_t value); /* 0x012e6d90 */
uint32_t ui_setting_flagged_value_count(uint32_t mode, uint32_t key); /* 0x012e6f18 */
uint32_t ui_setting_has_secondary_flagged_value(uint32_t mode, uint32_t key); /* 0x012e7024 */
int32_t ui_setting_lookup_compatible_row(const int32_t *values, uint32_t count, const int32_t *keys, const int32_t *table, uint32_t rows, uint32_t columns, uint32_t column, int32_t *output, uint32_t output_count); /* 0x012e7130 */
uint32_t ui_entry_pair_ready_count(const uint8_t *entries); /* 0x012e7264 */
uint32_t ui_entry_pair_any_ready(const uint8_t *entries); /* 0x012e72b8 */
void ui_setting_apply_to_slots(int32_t setting_id, uint32_t arg1, uint32_t arg2); /* 0x012e7d30 */
void ui_menu_input_state_block_copy(uint32_t selector); /* 0x012e7db0 */
uint32_t ui_rec_request_code_by_mode(uint32_t mode); /* 0x012e7e1c */
uint64_t ui_frame_set_op(uint64_t *words, uint32_t count, uint32_t bit, uint32_t operation); /* 0x012e7e90 */
uint64_t ui_frame_bit_op_ce48(uint32_t bit, uint32_t operation); /* 0x012e7f7c */
uint64_t ui_frame_bit_op_ce58(uint32_t bit, uint32_t operation); /* 0x012e80b0 */
uint64_t ui_frame_bit_op_ce38(uint32_t bit, uint32_t operation); /* 0x012e81ac */
int32_t ui_frame_test_bit_ce38(uint32_t bit); /* 0x012e82f8 */
uint32_t ui_frame_highest_set_bit_ce38(void); /* 0x012e8318 */
void ui_frame_selection_update(void); /* 0x012e8368 */
void ui_frame_clear_bit_in_ce38_and_ce48(uint32_t bit); /* 0x012e83c0 */
void ui_record_last_command(int32_t param_1, uint32_t param_2, uint32_t param_3, uint32_t param_4, uint32_t param_5); /* 0x012e863c */
int32_t ui_beep_level_to_command_id(uint32_t key); /* 0x012e86e4 */
uint32_t ui_setting_id_to_bit_index(uint32_t id); /* 0x012e8728 */
uint32_t ui_setting_bitset_word_index(uint32_t id); /* 0x012e87e0 */
uint32_t ui_setting_mode_flag_is_set(uint32_t id); /* 0x012e8814 */
uint32_t ui_setting_key_by_index_673(uint8_t index); /* 0x012e8904 */
uint32_t ui_setting_key_by_profile_3ad(uint8_t profile); /* 0x012e8ec0 */
uint32_t ui_setting_key_by_profile_3b4(uint8_t profile); /* 0x012e8f28 */
uint32_t ui_setting_key_by_profile_3bb(uint8_t profile); /* 0x012e8f90 */
uint32_t ui_setting_key_by_profile_3c2(uint8_t profile); /* 0x012e8ff8 */
int32_t ui_menu_setting_id_by_mode_byte(uint32_t id); /* 0x012e9060 */
int32_t ui_menu_setting_id_by_mode_and_sub_byte(void); /* 0x012e90e8 */
uint64_t ui_category_code_bit_is_set(uint32_t code); /* 0x012e9160 */
uint64_t ui_code_high_half_to_bit_mask(uint32_t code); /* 0x012e92d8 */
int32_t ui_category_has_bits_outside_mask(uint32_t category, uint64_t mask); /* 0x012e92e8 */
uint32_t ui_setting_key_by_mode_word_3e4(void); /* 0x012e9604 */
void ui_build_display_selection_commands(uint32_t *commands); /* 0x012e9664 */
void ui_pending_event_read(uint32_t *record); /* 0x012e989c */
uint32_t ui_input_reset_settings_9a0_9a1(uint32_t unused_arg0, uint32_t both); /* 0x012e993c */
void ui_notify_current_task_pointer(const char *info); /* 0x012e99a0 */
int32_t ui_publish_timed_device_notification(const char *info, uint32_t event_type, uint32_t event_value, uint64_t arg); /* 0x012e9a04 */
uint32_t ui_calculate_mode_dependent_delay_value(void); /* 0x012e9b14 */
int32_t ui_send_notification_with_origin(const void *info, uint32_t value, uint64_t origin); /* 0x012e9d78 */
int32_t ui_send_notification(const void *info, uint32_t value); /* 0x012e9dbc */
int32_t ui_send_error_notification(const void *info, uint64_t origin); /* 0x012e9e00 */
int32_t ui_report_api_error(const char *message); /* 0x012e9e38 */
int32_t ui_send_event(uint32_t code, uint32_t argument); /* 0x012e9f0c */
void ui_send_event_with_payload(uint32_t code, uint32_t argument, const uint8_t *payload); /* 0x012ea104 */
void ui_apply_changed_display_selection_commands(void); /* 0x012ea28c */
void ui_input_set_record_mode(uint32_t value); /* 0x012ea4ac */
void ui_input_set_mode_record_func_option(uint32_t value); /* 0x012ea544 */
void ui_input_set_auto_lever(uint32_t value); /* 0x012ea5dc */
void ui_input_set_movie_still_record_mode(uint32_t value); /* 0x012ea674 */
void ui_input_set_cont_mode(uint32_t value); /* 0x012ea70c */
void record_set_single_rec_mode(uint32_t mode); /* 0x012ea7a4 */
void ui_input_set_cond_bracket_ae_num(uint8_t value); /* 0x012ea828 */
void ui_input_set_cond_bracket_ae_count_now(uint8_t value); /* 0x012ea8e4 */
void ui_input_set_macro_mode(uint32_t value); /* 0x012eaa8c */
void ui_input_set_manner_mode(uint32_t value); /* 0x012eab30 */
void ui_input_set_quick_init(uint32_t value); /* 0x012eabc8 */
void ui_input_set_photometry(uint32_t value); /* 0x012eae48 */
void ui_input_set_ae_area_linkage_af_area(uint32_t value); /* 0x012eaee0 */
void ui_input_set_white_balance(uint32_t value); /* 0x012eaf78 */
void ui_input_set_mode_lcd_postview(uint32_t value); /* 0x012eb094 */
void ui_input_set_focus_mode(uint32_t value); /* 0x012eb12c */
void ui_input_set_pre_af_mode(uint32_t value); /* 0x012eb1c4 */
void ui_input_set_mode_through_exp_prev(uint32_t value); /* 0x012eb25c */
void ui_input_set_mode_through_wb_prev(uint32_t value); /* 0x012eb2f4 */
void ui_input_set_release_focus_priority_saf(uint32_t value); /* 0x012eb38c */
void ui_input_set_release_focus_priority_caf(uint32_t value); /* 0x012eb424 */
void ui_input_set_ea_pixel(uint32_t value); /* 0x012eb4bc */
void ui_input_set_ea_pixel_movie(uint32_t value); /* 0x012eb554 */
void ui_input_set_mode_sr_auto(uint32_t value); /* 0x012eb5ec */
void ui_input_set_movie_drv_still_pixel(uint32_t value); /* 0x012eb684 */
void ui_input_set_quality(uint32_t value); /* 0x012eb71c */
void ui_input_set_movie_fps(uint32_t value); /* 0x012eb7b4 */
void ui_input_set_movie_play_fps(uint32_t value); /* 0x012eb84c */
void ui_input_set_movie_bps(uint32_t value); /* 0x012eb8e4 */
void ui_input_set_aspect(uint32_t value); /* 0x012eb97c */
void ui_input_set_movie_drv_still_aspect(uint32_t value); /* 0x012eba14 */
void ui_input_set_ccd_raw(uint32_t value); /* 0x012ebaac */
void ui_input_set_compress(uint32_t value); /* 0x012ebb44 */
void ui_input_set_noise_reduction(uint32_t value); /* 0x012ebbe0 */
void ui_input_set_movie_time_nr(uint32_t value); /* 0x012ebc78 */
void ui_input_set_clarity(uint32_t value); /* 0x012ebd10 */
void ui_input_set_sharpness(uint32_t value); /* 0x012ebda8 */
void ui_input_set_super_resolution_zoom(uint32_t value); /* 0x012ebe40 */
void ui_input_set_super_resolution_zoom_step(uint32_t value); /* 0x012ebed8 */
void ui_input_set_super_resolution_quality(uint32_t value); /* 0x012ebf70 */
void ui_input_set_rec_crop_mode(uint32_t value); /* 0x012ec008 */
void ui_input_set_bracket_mode(uint32_t value); /* 0x012ec0a0 */
void ui_input_set_lens_conv_setting(uint32_t value); /* 0x012ec138 */
void ui_input_set_mode_rec_nd_filter(uint32_t value); /* 0x012ec1d0 */
void ui_input_set_fulltime_mf(uint32_t value); /* 0x012ec268 */
void ui_input_set_ftm_status(uint32_t value); /* 0x012ec300 */
void ui_input_set_saturation(uint32_t value); /* 0x012ec398 */
void ui_input_set_contrast(uint32_t value); /* 0x012ec430 */
void ui_input_set_iso(uint32_t value); /* 0x012ec4c8 */
void ui_input_set_iso_limit(uint32_t value); /* 0x012ec560 */
void ui_input_set_slow_shutter_speed_limit(uint32_t value); /* 0x012ec5f8 */
void ui_input_set_color(uint32_t value); /* 0x012ec690 */
void ui_input_set_mode_gps_set(uint32_t value); /* 0x012ec728 */
void ui_input_set_mode_gps_log(uint32_t value); /* 0x012ec7c0 */
void ui_input_set_mode_mf_assist_type(uint32_t value); /* 0x012ec858 */
void ui_input_set_mode_mf_assist_split(uint32_t value); /* 0x012ec8f0 */
void ui_input_set_mode_mf_assist_peaking(uint32_t value); /* 0x012ec988 */
void ui_input_set_mode_mf_assist_peaking_color(uint32_t value); /* 0x012eca20 */
void ui_input_set_exposure(uint32_t value); /* 0x012ecabc */
void ui_input_set_multi_exposure_mode(uint32_t value); /* 0x012ecb54 */
void ui_input_set_ai_af_detect_mode(uint64_t value); /* 0x012ecbec */
void ui_input_set_program_shift(int8_t value); /* 0x012ecc70 */
void ui_input_set_flicker_less(uint32_t value); /* 0x012eccf4 */
void ui_input_set_hi_freq_flk_less(uint32_t value); /* 0x012ecd8c */
void ui_input_set_shutter_type(uint32_t value); /* 0x012ece24 */
void ui_input_set_shutter_speed(uint32_t value); /* 0x012ecebc */
void ui_input_set_shutter_speed_hi_freq_flk_less(uint32_t value); /* 0x012ecf54 */
void ui_input_set_keep_shutter_speed_step(uint8_t value); /* 0x012ecfec */
void ui_input_set_keep_f_number_step_a(uint8_t value); /* 0x012ed070 */
void ui_input_set_keep_f_number_step_m(uint8_t value); /* 0x012ed0f4 */
void ui_input_set_keep_f_number_step_movie(uint8_t value); /* 0x012ed178 */
void ui_input_set_keep_f_number_step_panorama(uint8_t value); /* 0x012ed1f4 */
void ui_input_set_keep_f_number_step_multi_expo(uint8_t value); /* 0x012ed270 */
void ui_input_set_keep_f_number_step_adv_mode_filter(uint8_t value); /* 0x012ed2ec */
void ui_input_set_keep_f_number_step_hdr(uint8_t value); /* 0x012ed368 */
void ui_input_set_change_aperture_step(int8_t value); /* 0x012ed3e4 */
void ui_input_set_cwb_area_area_x(int8_t value); /* 0x012ed468 */
void ui_input_set_cwb_area_area_y(int8_t value); /* 0x012ed4ec */
void record_set_area_ranging_rate(uint32_t rate); /* 0x012ed570 */
void ui_input_set_af_area_x(int8_t value); /* 0x012ed5f4 */
void ui_input_set_af_area_y(int8_t value); /* 0x012ed678 */
void ui_input_set_caf_ctrl_flag(uint32_t value); /* 0x012ed6fc */
void ui_input_set_menu_display_mode(uint32_t value); /* 0x012ed794 */
void ui_input_set_view_mode(uint32_t value); /* 0x012ed82c */
void ui_input_set_pc_control_mode(uint32_t value); /* 0x012ed8c4 */
void ui_input_set_mode_stand_by(uint32_t value); /* 0x012ed95c */
void ui_input_set_disp_mode(uint32_t value); /* 0x012ed9f4 */
void ui_input_set_performance(uint32_t value); /* 0x012eda8c */
void ui_input_set_performance_mode(uint32_t value); /* 0x012edb24 */
void ui_input_set_histogram_data(uint32_t rate); /* 0x012edbbc */
void ui_input_set_pinp_mode(uint32_t value); /* 0x012edc40 */
void input_set_mf_focus_expansion_area_x_redirect_to_af_area_x(int8_t value); /* 0x012edcd8 */
void ui_input_set_rec_check_depth(uint32_t rate); /* 0x012eddb8 */
void ui_input_set_mode_cir_confusion(uint32_t rate); /* 0x012ede3c */
void ui_input_set_mode_live_view(uint32_t value); /* 0x012edec0 */
void ui_input_set_area_ranging_rate(uint32_t rate); /* 0x012edf58 */
void ui_input_set_af_area_size_x(uint8_t value); /* 0x012edfdc */
void ui_input_set_af_area_size_y(uint8_t value); /* 0x012ee060 */
void ui_input_set_lcd_gain_mode(uint32_t value); /* 0x012ee0e4 */
void ui_input_set_lcd_evf_mode(uint32_t value); /* 0x012ee17c */
void ui_input_set_mode_eye_sensor(uint32_t value); /* 0x012ee234 */
void ui_input_set_av_out_mode(uint32_t value); /* 0x012ee2cc */
void ui_input_set_nt_pal(uint32_t value); /* 0x012ee364 */
void ui_input_set_lens_barrier(uint32_t value); /* 0x012ee3fc */
void ui_input_set_shutter_volume_ms_ef(uint32_t value); /* 0x012ee494 */
void ui_input_set_shutter_volume_es(uint32_t value); /* 0x012ee52c */
void ui_input_set_shutter_sound_ms_ef(uint32_t value); /* 0x012ee5c4 */
void ui_input_set_shutter_sound_es(uint32_t value); /* 0x012ee65c */
void ui_input_set_af_assist_led_mode(uint32_t value); /* 0x012ee6f4 */
void ui_input_set_adpt_ring(uint32_t value); /* 0x012ee78c */
void ui_input_set_zoom_pos_mem(uint32_t value); /* 0x012ee824 */
void ui_input_set_mode_digital_zoom(uint32_t value); /* 0x012ee8bc */
void ui_input_set_flash_red_eye_lighting(int32_t value); /* 0x012ee954 */
void ui_input_set_mode_blurring_correct(uint32_t value); /* 0x012ee9d0 */
void ui_input_set_mode_move_detect(uint32_t value); /* 0x012eea68 */
void ui_input_set_mode_blurring_strength(uint32_t value); /* 0x012eeb00 */
void ui_input_set_lens_ois_mode(uint32_t value); /* 0x012eeb98 */
void ui_input_set_mode_ele_blurring_correct(uint32_t value); /* 0x012eec30 */
void ui_input_set_mode_blurring_correct_prev(uint32_t value); /* 0x012eecc8 */
void ui_input_set_mode_enhanced_mod(uint32_t value); /* 0x012eed60 */
void ui_input_set_mode_jpeg_inner_jpeg(uint32_t value); /* 0x012eedf8 */
void ui_input_set_grain(uint32_t value); /* 0x012eee90 */
void ui_input_set_grain_size(uint32_t value); /* 0x012eef28 */
void ui_input_set_fsim(uint32_t value); /* 0x012eefc0 */
void ui_input_set_fsim_bracket(uint32_t value, int32_t slot); /* 0x012ef058 */
void ui_input_set_black_tone(uint32_t value); /* 0x012ef138 */
void ui_input_set_gm_tone(uint32_t value); /* 0x012ef1d0 */
void ui_input_set_mode_zebra(uint32_t rate); /* 0x012ef254 */
void ui_input_set_mode_zebra_level(uint32_t value); /* 0x012ef2d8 */
void ui_input_set_drange(uint32_t value); /* 0x012ef354 */
void ui_input_set_wide_dr(uint32_t value); /* 0x012ef3ec */
void ui_input_set_crop_ratio(uint32_t rate); /* 0x012ef484 */
void ui_input_set_wb_com(uint32_t value, uint32_t key, uint32_t index); /* 0x012ef508 */
void ui_input_set_self_timer(uint32_t value); /* 0x012ef5f4 */
void ui_input_set_expand_mag(uint8_t value); /* 0x012ef68c */
void ui_input_set_keep_opt_zoom_pos_0(uint8_t value); /* 0x012ef710 */
void ui_input_set_keep_opt_zoom_pos_1(uint8_t value); /* 0x012ef794 */
void ui_input_set_lcd_brightness(uint32_t value); /* 0x012ef820 */
void ui_input_set_stop_lcd_back_light(uint32_t value); /* 0x012ef8b8 */
void ui_input_set_film_simulation_reflection(uint32_t value); /* 0x012ef950 */
void ui_input_set_cont_af_chase(uint32_t value); /* 0x012ef9e8 */
void ui_input_set_turning_direction(uint32_t value); /* 0x012efa80 */
void ui_input_set_turning_angle(uint32_t value); /* 0x012efb18 */
void ui_input_set_rec_highlight(uint32_t value); /* 0x012efbb0 */
void ui_input_set_rec_shadow(uint32_t value); /* 0x012efc48 */
void ui_input_set_color_space(uint32_t value); /* 0x012efce0 */
void ui_input_set_kb_correct(uint32_t value); /* 0x012efd78 */
void ui_input_set_leq(uint32_t value); /* 0x012efe10 */
void ui_input_set_rec_fps(uint32_t value); /* 0x012efea8 */
void ui_input_set_cont_num(uint32_t value); /* 0x012eff40 */
void ui_input_set_iso_bracket(uint32_t value); /* 0x012effd8 */
void ui_input_set_wb_bracket(uint32_t value); /* 0x012f0070 */
void ui_input_set_focal_length(uint32_t rate); /* 0x012f0108 */
void ui_input_set_lens_dist(uint32_t value); /* 0x012f018c */
void ui_input_set_lens_vignette(int8_t value); /* 0x012f02d8 */
void record_set_lens_adapter_name(const uint8_t *name); /* 0x012f035c */
void ui_input_set_water_proof(uint32_t value); /* 0x012f03e4 */
void ui_input_set_adv_filter(uint32_t value); /* 0x012f047c */
void ui_input_set_ovf_eco_power(uint32_t value); /* 0x012f0514 */
void ui_input_set_mode_aperture_ring(uint32_t value); /* 0x012f06d4 */
void ui_input_set_mode_manual_zoom(uint32_t value); /* 0x012f0764 */
void ui_input_set_mode_lens_adpt(uint32_t value); /* 0x012f07f4 */
void ui_input_set_mode_lens_blurring_kind(uint32_t value); /* 0x012f0884 */
void ui_input_set_lens_support_leq(uint32_t value); /* 0x012f0914 */
void ui_input_set_finder(uint32_t value); /* 0x012f09a4 */
void ui_input_set_media_write(uint32_t value); /* 0x012f0a34 */
void ui_input_set_mode_hdmi_out_info(uint32_t rate); /* 0x012f0acc */
void ui_input_set_af_ex_target(uint32_t value); /* 0x012f0bd4 */
void ui_input_set_af_ex_speed(uint32_t value); /* 0x012f0c6c */
void ui_input_set_af_ex_zone_prio(uint32_t value); /* 0x012f0d04 */
void ui_input_set_af_ex_af_speed(uint32_t value); /* 0x012f0d9c */
void ui_input_set_rec_trigger(uint32_t value); /* 0x012f0e34 */
void ui_input_set_hdmi_video_out(uint32_t value); /* 0x012f0ecc */
void ui_input_set_hdmi_flog_hlg_out(uint32_t value); /* 0x012f0f64 */
void ui_input_set_hdmi_raw_out(uint32_t value); /* 0x012f0ffc */
void ui_input_set_rec_sound_ch(uint32_t value); /* 0x012f112c */
void ui_input_set_rec_sound_hdmi_source(uint32_t value); /* 0x012f11c4 */
void ui_input_set_rec_sound_monitoring_source(uint32_t value); /* 0x012f125c */
void ui_input_set_time_code_countup(uint32_t value); /* 0x012f12f4 */
void ui_input_set_time_code_dropframe(uint32_t value); /* 0x012f138c */
void ui_input_set_time_code_hdmi(uint32_t value); /* 0x012f1424 */
void ui_input_set_s1_ae_lock(uint32_t value); /* 0x012f14bc */
void ui_input_set_s1_af_search(uint32_t value); /* 0x012f1554 */
void ui_input_set_flash_flash_kind(uint32_t mode); /* 0x012f15ec */
void ui_input_set_flash_flash_model_no(uint32_t mode); /* 0x012f1670 */
void ui_input_set_flash_pop_status(uint32_t value); /* 0x012f16f4 */
void ui_input_set_flash_flash_state(uint32_t mode); /* 0x012f1778 */
void ui_input_set_flash_flash_info_single_flash_pattern(uint32_t mode); /* 0x012f17fc */
void ui_input_set_flash_flash_info_single_flash_bias_value(uint32_t mode); /* 0x012f1880 */
void ui_input_set_flash_emission_amount(uint16_t value); /* 0x012f1904 */
void ui_input_set_flash_group_pattern(uint32_t group, uint32_t value); /* 0x012f1974 */
void ui_input_set_flash_group_bias_value(uint32_t group, uint32_t value); /* 0x012f1a4c */
void ui_input_set_flash_group_emiss_amount(uint32_t group, uint16_t value); /* 0x012f1b24 */
void ui_input_set_flash_ext_bias_value(uint32_t value); /* 0x012f1bdc */
void ui_input_set_flash_flash_ttl_mode(uint32_t mode); /* 0x012f1c4c */
void ui_input_set_flash_fp_flash_sync_mode(uint32_t mode); /* 0x012f1cd0 */
void ui_input_set_ext_flash_zoom(uint16_t value); /* 0x012f1d54 */
void ui_input_set_wide_panel(uint32_t value); /* 0x012f1dc4 */
void ui_input_set_flash_ext_flash_dist(uint32_t mode); /* 0x012f1e48 */
void ui_input_set_flash_ext_flash_ttl_ratio(uint32_t mode); /* 0x012f1ecc */
void ui_input_set_ext_flash_multi_times(uint16_t value); /* 0x012f1f50 */
void ui_input_set_flash_frequency(uint16_t value); /* 0x012f1fc0 */
void ui_input_set_ext_flash_emiss_amount_led(uint16_t value); /* 0x012f2030 */
void ui_input_set_flash_ttl_lock(uint32_t value); /* 0x012f20a0 */
void ui_input_set_ext_flash_led_catch(uint32_t value); /* 0x012f2124 */
void ui_input_set_ext_flash_led_af(uint32_t value); /* 0x012f21a0 */
void ui_input_set_ext_flash_master_gr(uint32_t value); /* 0x012f221c */
void ui_input_set_ext_flash_master_ch(uint8_t value); /* 0x012f2298 */
void ui_input_set_ext_flash_emit_test_permit(uint32_t value); /* 0x012f2300 */
void ui_input_set_send_to_ext_flash(uint32_t value); /* 0x012f2370 */
void ui_input_set_live_view_quality(uint32_t value); /* 0x012f23e0 */
void ui_input_set_live_view_pixel(uint32_t value); /* 0x012f2450 */
void ui_input_set_warn_high_light(uint32_t value); /* 0x012f24c0 */
void ui_input_set_specification(uint32_t value); /* 0x012f2530 */
void ui_input_set_uw_cont_num(uint32_t value); /* 0x012f25ac */
void ui_input_set_amount_shift(uint8_t value); /* 0x012f2614 */
void ui_input_set_interval(uint8_t value); /* 0x012f267c */
void ui_input_set_sensitivity_gain_lo(uint16_t value); /* 0x012f26e4 */
void ui_input_set_sensitivity_gain_hi(uint16_t value); /* 0x012f2754 */
void ui_input_set_disp_mode_two_screens_type(uint32_t rate); /* 0x012f27c4 */
void ui_input_set_power_save_timing_info(uint32_t value); /* 0x012f2848 */
void ui_input_set_vignt_correct(uint32_t value); /* 0x012f28b8 */
void ui_input_set_lens_kind(uint32_t rate); /* 0x012f293c */
void ui_input_set_movie_compress(uint32_t value); /* 0x012f29c0 */
void ui_input_set_movie_codec(uint32_t value); /* 0x012f2a58 */
void ui_input_set_mode_movie_format(uint32_t rate); /* 0x012f2af0 */
void ui_input_set_movie_media_record(uint32_t value); /* 0x012f2b74 */
void ui_input_set_record_flog_hlg_out(uint32_t value); /* 0x012f2c0c */
void ui_input_set_movie_yc_format(uint32_t value); /* 0x012f2d3c */
void ui_input_set_prores_quality(uint32_t value); /* 0x012f2dd4 */
void ui_input_set_proxy_save_codec(uint32_t value); /* 0x012f2e6c */
void ui_input_set_proxy_save_media(uint32_t value); /* 0x012f2ef4 */
void ui_input_set_interval_stabilization(uint32_t rate); /* 0x012f2f7c */
void ui_input_set_focus_limit_info(uint32_t mode, uint16_t value_0, uint16_t value_1); /* 0x012f3000 */
void ui_input_set_multi_exposure_setting(uint32_t value); /* 0x012f30d0 */
void ui_input_set_pixel_shift_interval(uint8_t value); /* 0x012f3168 */
void ui_input_set_eye_sensor_sts(int32_t value); /* 0x012f31d8 */
void ui_input_set_live_view_type(uint32_t value); /* 0x012f3254 */
void ui_input_set_live_view_draw_black(uint32_t value); /* 0x012f32ec */
void ui_input_set_still_format(uint32_t rate); /* 0x012f3384 */
void ui_input_set_caption_setting(uint32_t rate); /* 0x012f3594 */
void ui_input_set_movie_rec_volume(uint32_t mode); /* 0x012f3724 */
void info_set_lens_execution(uint32_t finished); /* 0x012f3848 */
void info_set_err_lens_terminal(uint32_t finished); /* 0x012f3974 */
void info_set_err_lens_communication(uint32_t finished); /* 0x012f3a14 */
void info_set_err_lens_iris_err(uint32_t finished); /* 0x012f3ab4 */
void info_set_err_lens_focus_err(uint32_t finished); /* 0x012f3b54 */
void info_set_err_lens_zooming_err(uint32_t finished); /* 0x012f3bf4 */
void info_set_err_lens_ois_err(uint32_t finished); /* 0x012f3c94 */
void info_set_err_lens_fw_compatible_old_lens(uint32_t finished); /* 0x012f3d34 */
void info_set_err_lens_fw_compatible_old_body(uint32_t finished); /* 0x012f3dd4 */
void info_set_err_lens_fw_un_supported_lens(uint32_t finished); /* 0x012f3e74 */
void record_set_lens_communication_retry_count(uint8_t count); /* 0x012f3f14 */
void info_set_mount_adapter_exist(uint32_t finished); /* 0x012f4040 */
void info_set_hc_mount_adapter_exist(uint32_t finished); /* 0x012f40e0 */
void ui_input_set_mode_shutter_control(uint32_t value); /* 0x012f4180 */
void info_set_focal_length(uint16_t value); /* 0x012f4210 */
void ui_info_set_iris_ring_cnt(int16_t value); /* 0x012f429c */
void ui_debug_format_message(void); /* 0x012f4454 */
void ui_input_set_mode_remote_rec(uint32_t value); /* 0x012f463c */
void ui_input_set_mode_remote_rec_sts(uint32_t value); /* 0x012f46d4 */
void ui_input_set_mode_dual_slot(uint32_t value); /* 0x012f476c */
void ui_input_set_shadowing(uint32_t value); /* 0x012f4804 */
void ui_input_set_blue_effect(uint32_t rate); /* 0x012f489c */
void ui_input_set_smooth_skin(uint32_t rate); /* 0x012f4920 */
void ui_input_set_rec_movie_crop_mode(uint32_t value); /* 0x012f49a4 */
void ui_info_set_hdmi_4k_out_err_disp_flag(uint32_t value); /* 0x012f524c */
void ui_info_set_hdmi_4k_out_release_ng_flag(uint32_t value); /* 0x012f52d8 */
void ui_info_set_hdmi_raw_out_err_disp_flag(uint32_t value); /* 0x012f547c */
void ui_info_set_hdmi_bm_raw_out_err_disp_flag(uint32_t value); /* 0x012f5508 */
void info_set_init_status(uint32_t finished); /* 0x012f5800 */
void ui_info_set_ac_adapter(uint32_t value); /* 0x012f5a84 */
void ui_info_set_ac_adapter_gp(uint32_t value); /* 0x012f5b10 */
void ui_disp_control_set(uint32_t value); /* 0x012f5f84 */
void ui_info_set_disp_param_indefinite(uint32_t value); /* 0x012f61b4 */
void ui_set_current_disp_id(uint32_t id); /* 0x012f6240 */
void ui_info_set_zoom_mode(uint32_t value); /* 0x012f64b4 */
void ui_info_set_mode_chg_hold_mode_dial(uint32_t value); /* 0x012f6614 */
void info_set_abort_status(uint32_t finished); /* 0x012f695c */
void ui_info_set_key_repeat_forced_valid_key(uint32_t value); /* 0x012f6b28 */
void info_set_rec_menu_s1_ng_erase(uint32_t finished); /* 0x012f6e0c */
void ui_info_set_shop_demo_is_on(uint32_t value); /* 0x012f6fd4 */
void ui_info_set_lcd_evf_status(uint32_t value); /* 0x012f72b8 */
void info_set_eye_sensor_status(uint32_t finished); /* 0x012f7370 */
void info_set_display_status(uint32_t finished); /* 0x012f7410 */
void info_set_uilib_disp_clear_flg(uint32_t finished); /* 0x012f7550 */
void ui_info_set_xlr_adapter_detect(uint32_t value); /* 0x012f79e4 */
void ui_info_set_xlr_chg_sts_in_recording(uint32_t value); /* 0x012f7b34 */
void record_set_rec_mode_flag(uint32_t finished); /* 0x012f7e48 */
void record_set_init_setup_status(uint32_t finished); /* 0x012f7ee8 */
void record_set_pre_play_pow_off_flag(uint32_t finished); /* 0x012f7f88 */
void record_set_pre_play_status(uint32_t finished); /* 0x012f8028 */
void record_set_tp_touching(uint32_t touching); /* 0x012f82a8 */
int32_t ui_flash_ext_type_get_cached(uint32_t *record); /* 0x012f8460 */
int32_t sys_flash_ext_get_data(uint8_t *buffer); /* 0x012f8654 */
void info_set_pcsh_force_mode_chg_flg(uint32_t finished); /* 0x012f87a8 */
void info_set_current_pairing_select_flg(uint32_t finished); /* 0x012f8f8c */
void info_set_pairing_comp_disp_flg(uint32_t finished); /* 0x012f91f8 */
void ui_info_set_led_sts(uint32_t value); /* 0x012f9584 */
void info_set_evf_ext_guidance_flg(uint32_t finished); /* 0x012f9a84 */
void ui_lcd_rotate_set(uint32_t value); /* 0x012f9bc4 */
void ui_info_set_param(uint32_t value); /* 0x012f9c50 */
void ui_setup_set_fwup_notice_set_short_cut_status(uint32_t value); /* 0x012f9df4 */
void record_set_keep_rec_single_event_id(uint32_t value); /* 0x012f9f84 */
void record_set_multi_expo_view_type(uint32_t finished); /* 0x012fa010 */
void record_set_info_status(uint32_t value); /* 0x012fa0b0 */
void ui_input_set_histogram_mode(uint32_t value); /* 0x012fa13c */
void record_set_info_status_backup(uint32_t value); /* 0x012fa1f0 */
void record_set_mode_dial_flag(uint32_t finished); /* 0x012fa27c */
void record_set_mode_dial_auto_chg_flag(uint32_t value); /* 0x012fa31c */
void record_set_key_on_detect_flag(uint32_t finished); /* 0x012fa3bc */
void record_set_still_execute_flag(uint32_t finished); /* 0x012fa45c */
void record_set_opening_abort_flag(uint32_t finished); /* 0x012fa4fc */
void record_set_opening_read_yflag(uint32_t finished); /* 0x012fa59c */
void record_set_init_release_read_yflag(uint32_t finished); /* 0x012fa63c */
void record_set_init_camera_read_yflag(uint32_t finished); /* 0x012fa6dc */
void record_set_release_read_yflag(uint32_t finished); /* 0x012fa77c */
void record_set_camera_read_yflag(uint32_t finished); /* 0x012fa81c */
void record_set_view_read_yflag(uint32_t finished); /* 0x012fa8bc */
void record_set_view_abor_tflag(uint32_t finished); /* 0x012fa95c */
void record_set_pre_play_read_yflag(uint32_t finished); /* 0x012fa9fc */
void record_set_battery_change_read_yflag(uint32_t finished); /* 0x012faa9c */
void record_set_lcd_postview_read_yflag(uint32_t finished); /* 0x012fab3c */
void record_set_image_read_yflag(uint32_t finished); /* 0x012fabdc */
void record_set_comp_image_bu_fflag(uint32_t finished); /* 0x012fac7c */
void record_set_view_sto_pflag(uint32_t finished); /* 0x012fadbc */
void record_set_post_view_time_out_flag(uint32_t finished); /* 0x012fae5c */
void record_set_post_view_abort_flag(uint32_t finished); /* 0x012faefc */
void record_set_return_through_status_flag(uint32_t finished); /* 0x012faf9c */
void record_set_writing_star_tflag(uint32_t finished); /* 0x012fb03c */
void record_set_writing_sto_pflag(uint32_t finished); /* 0x012fb0dc */
void record_set_writing_abor_tflag(uint32_t finished); /* 0x012fb17c */
void record_set_req_rec_still_write_err_disp(uint32_t finished); /* 0x012fb21c */
void record_set_touch_bef_af_area_x(int8_t value); /* 0x012fb2bc */
void record_set_touch_button_sx(uint32_t status); /* 0x012fb49c */
void record_set_touch_button_sy(uint32_t status); /* 0x012fb514 */
void record_set_touch_button_ex(uint32_t status); /* 0x012fb58c */
void record_set_touch_button_ey(uint32_t status); /* 0x012fb604 */
void record_set_current_rec_touch_mode(uint32_t value); /* 0x012fb67c */
void record_set_is_return_af_area(uint8_t value); /* 0x012fb7ac */
void record_set_is_touch_s2_on(uint32_t touching); /* 0x012fb824 */
void record_set_tp_fn_event(uint32_t status); /* 0x012fb8b0 */
void record_set_key_ope_guide_disp(uint32_t status); /* 0x012fb928 */
void record_set_movie_touch_mode_user_ope_flg(uint32_t status); /* 0x012fb9a0 */
void record_set_movie_standby_rec_touch_mode(uint32_t status); /* 0x012fba18 */
void record_set_pcsh_lens_is_switch_flg(uint32_t value); /* 0x012fbbd0 */
void record_set_pcsh_usb_off_recv_flg(uint32_t finished); /* 0x012fbd10 */
void record_set_cont_s2_complet_eflag(uint32_t finished); /* 0x012fbef0 */
void record_set_interval_timer_countdown_star_tflag(uint32_t finished); /* 0x012fbf90 */
void record_set_matching_er_rflag(uint32_t finished); /* 0x012fc030 */
void record_set_matching_err_img_ch_gflag(uint32_t finished); /* 0x012fc0d0 */
void record_set_rec_rec_mode_chgflag(uint32_t finished); /* 0x012fc170 */
void record_set_rec_other_mode_chgflag(uint32_t finished); /* 0x012fc210 */
void record_set_cont_q_shot(uint32_t value); /* 0x012fc2b0 */
void record_set_osd_off_timer(uint32_t finished); /* 0x012fc33c */
void record_set_charge_flash_flg(uint32_t finished); /* 0x012fc3dc */
void record_set_selftimer_s2_off_is_detect(uint32_t finished); /* 0x012fc47c */
void record_set_self_timer_cnt(uint8_t count); /* 0x012fc51c */
void record_set_self_timer_countdown_finished(uint32_t finished); /* 0x012fc5a8 */
void record_set_recmode_sel_last(uint32_t finished); /* 0x012fc648 */
void record_set_recmode_sel_bef_last(uint32_t finished); /* 0x012fc6e8 */
void record_set_release_api_history(uint32_t value); /* 0x012fc788 */
void record_set_s2_api_history(uint32_t value); /* 0x012fc814 */
void record_set_raf_pixel(uint32_t value); /* 0x012fc8a0 */
void record_set_raf_quality(uint32_t value); /* 0x012fc92c */
void record_set_raf_aspect(uint32_t value); /* 0x012fc9b8 */
void record_set_raf_view(uint32_t finished); /* 0x012fca44 */
void record_set_rec_set_status(uint32_t value); /* 0x012fcae4 */
void info_set_rec_sp_mode_dial_status(uint32_t value); /* 0x012fcdbc */
void record_set_drive_dial_status(uint32_t value); /* 0x012fceb8 */
void record_set_exposure_status(uint32_t finished); /* 0x012fd350 */
void record_set_exp_status_auto_cancel(uint32_t finished); /* 0x012fd3f0 */
void record_set_exposure_setting_indicator(uint32_t finished); /* 0x012fd490 */
void record_set_ae_lock_cancel_flag(uint32_t finished); /* 0x012fd5d0 */
void record_set_af_lock_cancel_flag(uint32_t finished); /* 0x012fd670 */
void record_set_awb_lock_cancel_flag(uint32_t finished); /* 0x012fd710 */
void info_set_rec_mask_release(uint32_t value); /* 0x012fd7b0 */
void record_set_rec_error_flag(uint32_t finished); /* 0x012fd83c */
void record_set_through_abort_flag(uint32_t finished); /* 0x012fd8dc */
void record_set_face_focus_no(uint8_t count); /* 0x012fd97c */
void record_set_self_timer_s1_recbef(uint32_t value); /* 0x012fda08 */
void *ui_slot_block_set(uint32_t slot, const void *block); /* 0x012fda94 */
void ui_slot_state_snapshot_restore(void); /* 0x012fdac4 */
void ui_slot_state_snapshot_save(void); /* 0x012fdb1c */
void ui_flags_set_for_listed_ids(uint32_t *flags, const uint32_t *list, uint32_t count); /* 0x012fdb44 */
void record_set_pixel_unuserset(uint32_t index, uint8_t value); /* 0x012fdbb4 */
void record_set_pixel_iso_menu_guidance(uint32_t value); /* 0x012fdc70 */
void record_set_pixel_factor(uint32_t index, uint32_t value); /* 0x012fdcfc */
void record_clear_pixel_factors(void); /* 0x012fddb0 */
void record_set_iso_un_user_set(uint32_t index, uint8_t value); /* 0x012fde54 */
void record_set_raw_un_user_set(uint32_t index, uint8_t value); /* 0x012fdf10 */
void record_set_super_resolution_quality_un_user_set(uint32_t index, uint8_t value); /* 0x012fdfcc */
void record_set_iso_factor(uint32_t index, uint32_t value); /* 0x012fe088 */
void record_set_iso_super_resolution_quality(uint32_t index, uint32_t value); /* 0x012fe1f0 */
void record_set_fsim_un_user_set(uint32_t index, uint8_t value); /* 0x012fe490 */
void record_set_drange_unuserset(uint32_t index, uint8_t value); /* 0x012fe6a4 */
void record_set_wide_drange_un_user_set(uint32_t index, uint8_t value); /* 0x012fe760 */
void record_set_wide_drange_factor(void); /* 0x012fe974 */
void record_set_highlight_tone_un_user_set(uint32_t index, uint8_t value); /* 0x012fea18 */
void record_set_highlight_tone_factor(void); /* 0x012feb88 */
void record_set_shadow_tone_un_user_set(uint32_t index, uint8_t value); /* 0x012fec2c */
void record_set_focus_un_user_set(uint32_t index, uint8_t value); /* 0x012fee40 */
void record_set_contrast_un_user_set(uint32_t index, uint8_t value); /* 0x012ff054 */
void record_set_color_un_user_set(uint32_t index, uint8_t value); /* 0x012ff268 */
void record_set_color_factor(void); /* 0x012ff3d8 */
void record_set_sharpness_un_user_set(uint32_t index, uint8_t value); /* 0x012ff47c */
void record_set_cont_un_user_set(uint32_t index, uint8_t value); /* 0x012ff690 */
void record_set_face_detect_mode_un_user_set(uint32_t index, uint8_t value); /* 0x012ff8a4 */
void record_set_face_detect_mode_factor(uint32_t index, uint32_t value); /* 0x012ff960 */
void info_clear_rec_face_detect_factors(void); /* 0x012ffa14 */
void record_set_eye_af_un_user_set(uint32_t index, uint8_t value); /* 0x012ffab8 */
void record_set_detect_subject_status_un_user_set(uint32_t index, uint8_t value); /* 0x012ffccc */
void record_set_detect_subject_un_user_set(uint32_t index, uint8_t value); /* 0x012ffee0 */
void record_set_photometry_un_user_set(uint32_t index, uint8_t value); /* 0x013000f4 */
void record_set_focus_point_un_user_set(uint32_t index, uint8_t value); /* 0x01300308 */
void record_set_shutter_type_un_user_set(uint32_t index, uint8_t value); /* 0x0130051c */
void record_set_flicker_less_unuserset(uint32_t index, uint8_t value); /* 0x01300730 */
void record_set_movie_time_nr_un_user_set(uint32_t index, uint8_t value); /* 0x01300944 */
void record_set_movie_time_nr_factor(void); /* 0x01300a00 */
void record_set_shadowing_un_user_set(uint32_t index, uint8_t value); /* 0x01300aa4 */
void record_set_focus_mode_un_user_set(uint32_t index, uint8_t value); /* 0x01300cb8 */
void record_set_movie_fps_un_user_set(uint32_t index, uint8_t value); /* 0x01300ecc */
void record_set_movie_codec_h26_un_user_set(uint32_t index, uint8_t value); /* 0x013010e0 */
void record_set_hi_speed_movie_un_user_set(uint32_t index, uint8_t value); /* 0x013012f4 */
void record_set_t4k_out_un_user_set(uint32_t index, uint8_t value); /* 0x01301508 */
void record_set_t4k_out_factor(uint32_t index, uint32_t value); /* 0x013015c4 */
void record_set_fhd_out_un_user_set(uint32_t index, uint8_t value); /* 0x0130171c */
void record_set_hdmi_out_un_user_set(uint32_t index, uint8_t value); /* 0x01301930 */
void record_set_t4k_hdmi_sby_un_user_set(uint32_t index, uint8_t value); /* 0x01301b44 */
void record_set_crop_mode_un_user_set(uint32_t index, uint8_t value); /* 0x01301d58 */
void record_set_flg_hlg_un_user_set(uint32_t index, uint8_t value); /* 0x01301f6c */
void record_set_jpeg_heif_un_user_set(uint32_t index, uint8_t value); /* 0x01302180 */
void record_set_flash_pattern_com_un_user_set(uint32_t index, uint8_t value); /* 0x01302394 */
void record_set_release_done_bit(uint8_t count); /* 0x013025a8 */
void record_set_manual_focus_act(uint32_t finished); /* 0x013026d4 */
void record_set_charge_flash_pre_act(uint32_t finished); /* 0x01302774 */
void record_set_charge_flash_s1_on_pre_act(uint32_t finished); /* 0x01302814 */
void record_set_charge_flash_factor(uint32_t finished); /* 0x013028b4 */
void record_set_gps_power_serch(uint32_t finished); /* 0x01302954 */
void record_set_bis_err(uint32_t finished); /* 0x013029f4 */
void record_set_bis_communication_err(uint32_t finished); /* 0x01302a94 */
void record_set_req_power_save_nonope_off(uint32_t finished); /* 0x01302b34 */
void record_set_wlan_func(uint32_t finished); /* 0x01302bd4 */
void record_set_focus_bracket_timer_cnt(uint8_t count); /* 0x01302c74 */
void info_set_rec_continuous_shutter_cnt(uint32_t value); /* 0x01302d00 */
void record_set_hs_movie_mode(uint32_t finished); /* 0x01302d8c */
void record_set_hispeed_movie_pixel(uint32_t finished); /* 0x01302e2c */
void record_set_hispeed_movie_hdmi_only_pixel(uint32_t finished); /* 0x01302ecc */
void record_set_hispeed_movie_aspect(uint32_t finished); /* 0x01302f6c */
void info_set_rec_hispeed_movie_hdmi_only_aspect(uint32_t value); /* 0x0130300c */
void info_set_rec_hispeed_movie_fps_rec(uint32_t value); /* 0x013030ac */
void record_set_hispeed_movie_hdmi_only_fps_rec(uint32_t finished); /* 0x0130314c */
void record_set_hispeed_movie_fps_play(uint32_t finished); /* 0x013031ec */
void record_set_wlan_error_kind(uint32_t finished); /* 0x0130328c */
void record_set_wps_mode(uint32_t finished); /* 0x0130332c */
void record_set_pc_save_conn_kind(uint32_t finished); /* 0x013033cc */
void record_set_wlan_ap_conn_flg(uint32_t finished); /* 0x0130346c */
void record_set_rec_mode_chg_start(uint32_t finished); /* 0x01303638 */
void record_set_rec_mode_init_flg(uint32_t finished); /* 0x013036d8 */
void record_set_recmode_sr_auto_last(uint32_t value); /* 0x01303778 */
void record_set_movie_rec_flag(uint32_t finished); /* 0x013038a4 */
void record_set_movie_save_flag(uint32_t finished); /* 0x01303944 */
void record_set_movie_save_over_flag(uint32_t finished); /* 0x013039e4 */
void info_set_rec_pcsh_lv_img_is_zoom(uint32_t value); /* 0x01303a84 */
void info_set_rec_pcsh_lv_img_color(uint32_t value); /* 0x01303b24 */
void record_set_pcsh_is_in_pc_lv_img(uint32_t finished); /* 0x01303bb0 */
void record_set_pcsh_live_get_img_retry(uint32_t finished); /* 0x01303c50 */
void record_set_pcsh_live_chg(uint32_t finished); /* 0x01303cf0 */
void record_set_pc_stanby(uint32_t finished); /* 0x01303d90 */
void ui_input_set_mode_pc_rec(uint32_t value); /* 0x01303e30 */
void record_set_updaterec_redisp_ctl_flag(uint32_t finished); /* 0x01304048 */
void record_set_rec_menu_s1_hold(uint32_t finished); /* 0x013040e8 */
void record_set_s1_iso_status(uint32_t finished); /* 0x01304188 */
void record_set_pre_shoot_setting(uint32_t finished); /* 0x01304228 */
void record_set_pre_shoot_state(uint32_t finished); /* 0x013042c8 */
void record_set_bo3_d_first_shot_finish_flag(uint32_t finished); /* 0x01304368 */
void record_set_ub3_d_first_shot_zoom_pos(uint8_t count); /* 0x01304408 */
void info_set_rec_mf_move_pulse(int16_t value); /* 0x01304494 */
void record_set_s2setting_view_mode(uint32_t finished); /* 0x01304520 */
void record_set_af_status(uint32_t finished); /* 0x013045c0 */
void record_set_s2setting_recmode(uint32_t finished); /* 0x01304660 */
void record_set_s2setting_cont_mode(uint32_t finished); /* 0x01304700 */
void record_set_s2setting_shutter_speed(int32_t value); /* 0x013047a0 */
void record_set_last_lcd_evf_mode(uint32_t finished); /* 0x013048b0 */
void record_set_rec_standby_flg(uint32_t finished); /* 0x01304950 */
void record_set_init_rec_input_setting(uint32_t finished); /* 0x013049f0 */
void record_set_lens_init_seq_lens_power(uint32_t finished); /* 0x01304a90 */
void record_set_err_focal_plane_shutter_err(uint32_t finished); /* 0x01304bd0 */
void record_set_mf_dist_flag(uint32_t finished); /* 0x01304ef8 */
void record_set_interval_extend_flg(uint32_t finished); /* 0x01304f98 */
void info_update_rec_interval_pwr_off_continue_flag(uint32_t mask, uint32_t code); /* 0x01305038 */
void record_set_interval_mode_change_flg(uint32_t finished); /* 0x013050c0 */
void record_set_pcsh_setup_reset_flg(uint32_t finished); /* 0x01305160 */
void record_set_load_backup_settings_flg(uint32_t finished); /* 0x01305200 */
void record_set_pcsh_bulb_status(uint32_t value); /* 0x013052a0 */
void record_set_area_size(uint32_t value); /* 0x01305408 */
void record_set_s1_comp_af_lock_flg(uint32_t finished); /* 0x01305494 */
void record_set_movie_back_light_save(uint32_t finished); /* 0x01305534 */
void record_set_finder_zoom_status(uint32_t finished); /* 0x013055d4 */
void record_set_pixel_mapping_status(uint32_t finished); /* 0x01305674 */
void record_set_s1_lock_keep_focus_api_ctrl(uint32_t finished); /* 0x0130579c */
void record_set_s1_bright_frame_warning(uint32_t value); /* 0x0130583c */
void record_set_is_rec_init_after_s2_api(uint32_t finished); /* 0x01305954 */
void record_set_ae_lock_status(uint32_t value); /* 0x013059f4 */
void record_set_af_on_status(uint32_t value); /* 0x01305a80 */
void record_set_af_lock_status(uint32_t value); /* 0x01305b0c */
void record_set_ae_lock_command(uint32_t value); /* 0x01305b98 */
void record_set_af_lock_command(uint32_t value); /* 0x01305c24 */
void record_set_opaf_command(uint32_t value); /* 0x01305cb0 */
void record_set_awb_lock_command(uint32_t value); /* 0x01305d3c */
void record_set_ttl_flash_break(uint32_t touching); /* 0x01305dc8 */
void record_set_rec_rgb_histogram(uint32_t touching); /* 0x01305e54 */
void record_set_lcd_post_view_status(uint32_t value); /* 0x01305ee0 */
void record_set_front_command_assign_enabled(uint32_t enabled); /* 0x01305f6c */
void record_set_rec3_dlevel_status(uint32_t touching); /* 0x01306138 */
void record_set_face_select_mode(uint32_t touching); /* 0x013061c4 */
void record_set_face_select_mode_status(uint32_t touching); /* 0x01306250 */
void record_set_face_select_shot_status(uint32_t touching); /* 0x013062dc */
void record_set_face_select_mode_cancel_flag(uint32_t touching); /* 0x01306368 */
void record_set_usb_raw_dev_custom_setting_flg(uint32_t touching); /* 0x013063f4 */
void record_set_usb_raw_dev_ptp_err(uint32_t touching); /* 0x01306480 */
void record_set_is_movie(uint32_t touching); /* 0x0130650c */
void record_set_touch_zoom_disp(uint32_t touching); /* 0x01306598 */
void record_set_rec_stream_status(uint32_t status); /* 0x01306624 */
void record_set_movie_ca_fchase_status(uint32_t touching); /* 0x0130669c */
void record_set_rec_init_initial_completed(uint32_t touching); /* 0x01306728 */
void record_set_fwup_notice_alarm_flag(uint32_t touching); /* 0x013067b4 */
void record_set_record_mode(uint32_t finished); /* 0x01306840 */
void record_set_record_mode_org(uint32_t finished); /* 0x013068e0 */
void ui_menu_input_state_variant_copy(uint32_t selector); /* 0x01306980 */
void ui_menu_input_state_apply(uint32_t arg); /* 0x013069f4 */
void record_set_bef_record_mode(uint32_t finished); /* 0x01306a4c */
void record_set_before_menu_kind_anime_child(uint32_t value); /* 0x01306aec */
void info_set_rec_function_status(uint32_t value); /* 0x01306b78 */
void record_set_control_ring_status(uint32_t finished); /* 0x01306c18 */
void record_set_control_ring_main_menu(uint32_t finished); /* 0x01306cb8 */
void record_set_play_function_status(uint32_t finished); /* 0x01306d58 */
void record_set_wifi_menu_flg(uint32_t finished); /* 0x01306df8 */
void record_set_raw_status(uint32_t finished); /* 0x01306e98 */
void info_set_rec_cwb_menu(uint32_t value); /* 0x01306f38 */
void info_set_rec_custom_no(uint32_t value); /* 0x01306fe0 */
void info_set_rec_custom_no_movie(uint32_t value); /* 0x01307074 */
void record_set_custom_copy_no(uint32_t value); /* 0x01307108 */
void record_set_is_custom_movie_auto_save_flag(uint32_t value); /* 0x01307230 */
void info_set_menu_custom_call_no(uint8_t value, uint32_t index); /* 0x013072c4 */
void info_set_menu_custom_call_no_movie(uint8_t value, uint32_t index); /* 0x01307390 */
void record_set_custom_exe_flg(uint32_t value); /* 0x013074f0 */
void info_set_rec_custom_act_before_tab(uint32_t value); /* 0x01307584 */
void record_set_q_no(uint32_t value); /* 0x01307618 */
void record_set_address_manual_item_pos(uint32_t value); /* 0x013076a4 */
void record_set_act_before_tab(uint32_t value); /* 0x01307730 */
void record_set_act_before_page(uint32_t value); /* 0x013077bc */
void record_set_sys_setparam_on_recmenu_common_deinit(uint32_t finished); /* 0x013078d4 */
void info_set_menu_continue_setp_id(uint32_t finished); /* 0x01307974 */
void info_set_menu_change_notice_kind(uint32_t finished); /* 0x01307a14 */
void record_set_movie_silent_menu_flg(uint32_t finished); /* 0x01307ce4 */
void info_set_setup_format_exe_flag(uint32_t value); /* 0x013084d8 */
void info_set_play_fwd_count(uint32_t value); /* 0x013087bc */
void info_set_play_disp_mode(uint32_t value); /* 0x01308848 */
void info_set_play_date_init(uint32_t finished); /* 0x01308960 */
void info_set_play_date_start(uint32_t finished); /* 0x01308a00 */
void info_set_play_temp_date_num_in_media(uint32_t value); /* 0x01308aa0 */
void info_set_play_dpof_ana_state(uint32_t value); /* 0x01308b2c */
void info_set_play_info_state(uint32_t value); /* 0x01308f00 */
void info_set_play_prev_osd_state(uint32_t value); /* 0x01308f8c */
void info_set_play_rotate_status(uint32_t value); /* 0x01309018 */
void info_set_play_change_vol_head_phone_jack(uint32_t finished); /* 0x01309130 */
void info_set_play_play_state(uint32_t value); /* 0x013091d0 */
void info_set_play_voice_rec_status(uint32_t finished); /* 0x0130925c */
void info_set_play_play_setup_init_flg(uint32_t finished); /* 0x013097cc */
void info_set_play_face_disp_flag(uint32_t value); /* 0x0130990c */
void info_set_play_redeye_zoom_mode(uint32_t finished); /* 0x01309b3c */
void info_set_play_micro_multi_is_expand(uint32_t finished); /* 0x01309fd0 */
void info_set_play_fwd_dial_flg(uint32_t finished); /* 0x0130a070 */
void info_set_play_m_multi_date_chg_dial_flg(uint32_t finished); /* 0x0130a110 */
void info_set_play_date_thumb_cursor_non_disp_flg(uint32_t finished); /* 0x0130a1b0 */
void info_set_play_munu_func_exe_flag(uint32_t finished); /* 0x0130a250 */
void info_set_play_photo_book_select_repeat_flag(uint32_t finished); /* 0x0130a37c */
void info_set_play_pic_search_status(uint32_t finished); /* 0x0130a41c */
void info_set_play_pic_search_ready_flg(uint32_t finished); /* 0x0130a4bc */
void info_set_play_pic_search_kind(uint32_t finished); /* 0x0130a69c */
void info_set_play_search_black_frame_non(uint32_t finished); /* 0x0130a7dc */
void info_set_play_photo_book_thumbnail_status(uint32_t value); /* 0x0130a91c */
void info_set_play_photo_book_status(uint32_t value); /* 0x0130a9a8 */
void info_set_play_photo_book_read_err_status(uint32_t value); /* 0x0130aa34 */
void info_set_play_photo_book_animation_status(uint32_t value); /* 0x0130ab4c */
void info_set_play_raw_convert_flag(uint32_t value); /* 0x0130abd8 */
void info_set_play_raw_convert_start_mode(uint32_t value); /* 0x0130ac64 */
void info_set_play_raw_convert_data_read_status(uint32_t value); /* 0x0130acf0 */
void info_set_play_raw_convert_init_position_flag(uint32_t value); /* 0x0130ad7c */
void info_set_play_cont_sub_disp_sts(uint32_t value); /* 0x0130ae08 */
void info_set_play_cont_expand_disp_sts(uint32_t value); /* 0x0130ae94 */
void info_set_play_all_expand_sts(uint32_t value); /* 0x0130af20 */
void info_set_play_delete_total(uint32_t value); /* 0x0130afac */
void info_set_play_set_num(uint32_t value); /* 0x0130b038 */
void info_set_ext_temp_warn(uint32_t value); /* 0x0130b480 */
void info_set_play_remote_viewer_camera_state_response_flg(uint32_t finished); /* 0x0130b80c */
void info_set_sd_card_det_play_menu_init_flag(uint32_t value); /* 0x0130b94c */
void ui_input_set_declick_usable(uint32_t rate); /* 0x0130b9d8 */
void info_set_setup_mic_level_peak_hold_right(uint32_t value); /* 0x0130bae8 */
void info_set_setup_mic_level_peak_hold_left(uint32_t value); /* 0x0130bb74 */
void info_set_setup_xlr_level_peak_hold_right(uint32_t value); /* 0x0130bc00 */
void info_set_setup_xlr_level_peak_hold_left(uint32_t value); /* 0x0130bc8c */
void info_set_setup_param(uint32_t finished); /* 0x0130bda4 */
void info_set_play_change_slot_guide(uint32_t finished); /* 0x0130c1a4 */
void info_set_play_multi_select_ex_func(uint32_t value); /* 0x0130c684 */
void info_set_play_multi_select_ex_ftp_created_send_reserve_file_flag(uint32_t value); /* 0x0130c710 */
void info_set_play_multi_select_ex_heif_conv_over_flag(uint32_t value); /* 0x0130c9cc */
void info_set_mf_expand_mag_val(uint32_t value); /* 0x0130cc1c */
void info_set_ovf_sw_expand_mag_val(uint32_t value); /* 0x0130ccac */
uint32_t ui_hdmi_timecode_run_apply(void); /* 0x0130cd58 */
uint32_t ui_hdmi_timecode_drop_frame_apply(void); /* 0x0130ce00 */
uint32_t ui_repeat_mode_set(uint32_t mode); /* 0x0130d0b0 */
uint32_t ui_menu_variant_table_byte(uint32_t index); /* 0x0130e498 */
void record_set_communication_reg_func(uint32_t value); /* 0x0130e90c */
void processing_flags_update(void); /* 0x013125d0 */
uint32_t processing_group_has_kind_4(void); /* 0x01314fcc */
void ui_sys_passphrase_setup(void); /* 0x01316bb0 */
void ui_sys_anwbt_storagedata_init(void); /* 0x01316df4 */
uint32_t ui_frame_field_11d6c_is_nonzero(void); /* 0x01316e2c */
int32_t ui_record_parameter_has_pending_change(uint32_t setting); /* 0x01316e48 */
uint32_t processing_code_by_variant_and_mode(void); /* 0x01317284 */
uint32_t processing_gated_setting_9bb(void); /* 0x01317488 */
uint32_t ui_first_set_setting_in_2004_2006(void); /* 0x01317794 */
void ui_input_apply_movie_play_fps(void); /* 0x0131ba64 */
void ui_input_apply_movie_bps(void); /* 0x0131bc78 */
void ui_input_apply_hdmi_video_out(void); /* 0x0131bd28 */
int32_t ui_input_resolve_fulltime_mf(uint32_t mode); /* 0x0131c640 */
void ui_input_apply_black_tone_and_gm_tone(uint32_t mode); /* 0x0131c940 */
void ui_input_apply_wide_dr(uint32_t mode); /* 0x0131cb44 */
void ui_input_apply_grain(uint32_t mode); /* 0x0131cbdc */
void ui_input_apply_grain_size(uint32_t mode); /* 0x0131cc88 */
void ui_input_apply_shadowing(uint32_t mode); /* 0x0131cd08 */
void ui_input_apply_blue_effect(uint32_t mode); /* 0x0131cdb4 */
void ui_input_apply_hi_freq_flk_less(uint32_t mode); /* 0x0131cf7c */
void ui_input_apply_disp_mode(uint32_t mode); /* 0x0131d1dc */
void ui_input_apply_ovf_sw_expand_mag_val(void); /* 0x0131d334 */
void ui_input_apply_shutter_volume(void); /* 0x0131d3e8 */
void ui_input_apply_af_assist_led_mode(uint32_t mode); /* 0x0131d468 */
void ui_input_apply_rec_crop_mode(uint32_t mode); /* 0x0131d528 */
void ui_input_apply_super_resolution_zoom(uint32_t mode); /* 0x0131d7e4 */
void ui_input_apply_flash_red_eye_lighting(uint32_t mode); /* 0x0131d8ec */
void ui_input_apply_mode_move_detect(uint32_t mode); /* 0x0131d9d8 */
void ui_input_apply_clarity(uint32_t mode); /* 0x0131db44 */
void ui_input_apply_self_timer(uint32_t mode); /* 0x0131dbf0 */
void ui_input_apply_color_space(uint32_t mode); /* 0x0131dd24 */
void ui_input_apply_mf_assist_type(uint32_t mode); /* 0x0131e070 */
void ui_input_apply_mf_assist_peaking(uint32_t mode); /* 0x0131e1a8 */
void ui_input_apply_mf_assist_peaking_color(uint32_t mode); /* 0x0131e260 */
void ui_input_apply_rec_fps(uint32_t mode); /* 0x0131e2d8 */
void ui_input_apply_cont_af_chase(uint32_t mode); /* 0x0131e37c */
void ui_input_apply_cont_num(uint32_t mode); /* 0x0131e3e8 */
void ui_input_apply_s1_af_search(uint32_t mode); /* 0x0131e7a4 */
void ui_input_apply_cwb_area(void); /* 0x0131ed94 */
uint32_t ui_setting_resolve_variant_id(uint32_t id); /* 0x0131ee68 */
void ui_input_apply_mode_4k_standby(uint32_t mode); /* 0x0131efcc */
void ui_input_apply_lens_modes(void); /* 0x0131f12c */
void ui_input_apply_blurring_correct(uint32_t mode); /* 0x0131f3b8 */
void ui_input_apply_pre_af_mode(uint32_t mode); /* 0x0131f470 */
void ui_input_apply_movie_format_and_codec(void); /* 0x0131f760 */
void ui_input_apply_image_format(uint32_t select_a, uint32_t select_b, uint32_t quality_value, uint32_t size_value, uint32_t aspect_value); /* 0x0131f840 */
uint32_t ui_current_mode_dial_code(void); /* 0x01321150 */
uint32_t ui_input_cont_mode_value(void); /* 0x013219a0 */
void ui_input_update_cont_mode(uint32_t variant); /* 0x01321b28 */
void ui_input_update_single_rec_mode(uint32_t variant); /* 0x01321d00 */
uint32_t processing_gated_setting_9bd(void); /* 0x01322260 */
uint32_t ui_state4_setting_7b1_or_7b3_off(void); /* 0x0132262c */
void ui_menu_state_flag_update(void); /* 0x0132358c */
uint32_t ui_code_event_110_if_allowed(uint32_t send); /* 0x01324284 */
void ui_input_refresh_white_balance(uint32_t mode); /* 0x01325304 */
void ui_input_refresh_wb_com(uint32_t mode, uint32_t selector); /* 0x01325420 */
void ui_input_refresh_fsim(uint32_t mode); /* 0x0132578c */
void ui_input_refresh_drange(uint32_t mode); /* 0x0132594c */
void ui_input_refresh_color(uint32_t mode); /* 0x01325ac8 */
void ui_input_refresh_program_shift(uint32_t mode); /* 0x01325bd8 */
void ui_input_refresh_rec_highlight(uint32_t mode); /* 0x01325e74 */
void ui_input_refresh_rec_shadow(uint32_t mode); /* 0x01325f84 */
void ui_autoset_rec_condition_adjust(struct RecConditionBlock *state, const struct RecConditionBlock *in_state, uint32_t code, uint32_t phase); /* 0x01326184 */
void ui_input_refresh_iso_and_limits(uint32_t mode); /* 0x01326688 */
void focus_limit_preset_range(uint32_t preset, uint16_t *first, uint16_t *second); /* 0x013270b8 */
void ui_input_refresh_focus_limit_info(uint32_t mode); /* 0x01327164 */
uint32_t processing_code_for_mode_pair(uint32_t value, uint32_t setting); /* 0x01327dd8 */
void processing_rec_condition_block_build(struct RecConditionBlock *block); /* 0x01327e30 */
void ui_input_apply_photometry(uint32_t mode); /* 0x01329a04 */
void ui_input_apply_exposure(uint32_t mode); /* 0x01329eb4 */
void ui_input_apply_lcd_evf_mode(void); /* 0x0132a034 */
void ui_input_apply_area_ranging_rate(uint32_t mode); /* 0x0132a0ac */
void ui_input_apply_af_area_size(uint32_t mode); /* 0x0132a2bc */
uint32_t ui_super_resolution_zoom_is_available(void); /* 0x0132a3e0 */
uint32_t ui_af_area_coordinate_scaled(uint32_t key, uint32_t area_kind); /* 0x0132a5b0 */
void ui_input_apply_af_area_y(uint32_t mode); /* 0x0132a6a0 */
void ui_af_area_move_position(uint32_t command, int8_t *x_out, int8_t *y_out, uint32_t *flag_out, uint32_t kind); /* 0x0132a73c */
void ui_input_apply_af_area_position(void); /* 0x0132aaac */
void ui_input_apply_focus_settings(uint32_t mode); /* 0x0132aaf0 */
void ui_input_apply_mf_expand_mag(void); /* 0x0132ab90 */
uint32_t ui_setting_cd_differs(void); /* 0x0132ad9c */
uint32_t processing_setting_8ed_kind_resolved(uint32_t kind); /* 0x0132aef8 */
uint32_t ui_camera_state_status_resolve(uint32_t selector); /* 0x0132afa8 */
uint32_t ui_camera_state_status_get(void); /* 0x0132b3ec */
uint32_t processing_rec_codes_reconcile(uint32_t *mode_code, uint32_t *pair_code, uint32_t *code_634, uint32_t *code_637); /* 0x0132b8dc */
void ui_record_mode_resolve(uint32_t *mode_out, uint32_t *sub_out); /* 0x0132bb10 */
void ui_input_apply_digital_zoom(uint32_t variant); /* 0x0132c0f8 */
void ui_input_refresh_all(uint32_t mode); /* 0x0132c620 */
void ui_menu_state_refresh(uint32_t arg); /* 0x0132ffc8 */
void ui_input_initialize_all(void); /* 0x01330238 */
uint32_t ui_mode_category(void); /* 0x01332be0 */
int32_t ui_menu_code_765_by_row_pair(uint32_t row, uint32_t column); /* 0x0133374c */
int32_t ui_menu_code_772_by_row_pair(uint32_t row, uint32_t column); /* 0x01333804 */
int32_t ui_menu_code_77f_by_row_pair(uint32_t row, uint32_t column); /* 0x013338bc */
int32_t ui_menu_code_66a_by_bank_flag(uint32_t source); /* 0x01333aec */
int32_t ui_aspect_code_by_variant(void); /* 0x01333b70 */
int32_t ui_menu_code_753_mapped_with_762_check(uint32_t mode, uint32_t index); /* 0x01333df4 */
uint32_t ui_menu_code_753_with_762_check(uint32_t mode); /* 0x01333edc */
int32_t ui_menu_code_753_by_row(uint32_t index); /* 0x01333fa4 */
int32_t ui_setting_map_chain(uint32_t arg0); /* 0x01334c90 */
void ui_setting_map_set(uint32_t arg0, uint32_t arg1); /* 0x01334d10 */
int32_t ui_menu_code_1ca_by_179(void); /* 0x01336980 */
uint32_t ui_setting_code_for_slot(void); /* 0x013374f4 */
uint64_t processing_key_table_value(uint32_t group, uint32_t index, uint32_t count, uint64_t key); /* 0x01337778 */
uint32_t processing_key_table_has_key(uint32_t group, uint32_t index, uint64_t key); /* 0x01337934 */
void ui_setting_store_blurring_correct(void); /* 0x01337a04 */
int32_t ui_menu_code_699_to_69b_by_index(uint32_t index); /* 0x01337bd0 */
uint32_t processing_setting_8ed_kind(void); /* 0x01337d18 */
uint32_t processing_setting_5ba_kind(void); /* 0x01337e1c */
uint32_t setting_863_code_is_11(uint32_t selector); /* 0x01338260 */
void ui_option_apply(uint32_t arg0, uint32_t arg1, const void *table, uint32_t mode); /* 0x01339518 */
void ui_option_refresh(uint32_t mode); /* 0x0133964c */
void ui_setting_5bc_refresh(void); /* 0x013396b0 */
void ui_bt_slot_setting_write_blob_3dc(uint32_t mode, uint32_t slot, const void *data); /* 0x0133b5a8 */
void ui_bt_slot_setting_write_value_3ec(uint32_t mode, uint32_t slot, uint32_t value); /* 0x0133b624 */
void ui_bt_slot_setting_write_blob_40c(uint32_t mode, uint32_t slot, const void *data); /* 0x0133b6e8 */
void ui_bt_slot_setting_write_value_41c(uint32_t mode, uint32_t slot, uint32_t value); /* 0x0133b754 */
void ui_bt_slot_setting_write_value_42c(uint32_t mode, uint32_t slot, uint32_t value); /* 0x0133b7ac */
void imgdc_register_setup(uint32_t mode, uint32_t flag); /* 0x0133c168 */
uint8_t log_parse_format(const char *spec, uint32_t *left, uint32_t *zero, int32_t *width); /* 0x0133c278 */
void debug_ring_trace_entry_hook(const void *ring, const void *entry); /* 0x0133c328 */
int32_t log_format_decimal(char *out, uint32_t magnitude, const char *spec); /* 0x0133c5e0 */
void ui_debug_append_text(const char *text); /* 0x0133c73c */
void ui_debug_ring_init(void *hook_first, void *hook_second); /* 0x0133c9c4 */
void log_printf(const char *tag, const char *format, ...); /* 0x0133cacc */
int32_t ui_debug_read_buffer(uint32_t capacity, uint32_t *copied, uint32_t *was_full, uint8_t *destination); /* 0x0133d028 */
int32_t debug_memory_read(uint32_t length, const uint8_t *source, uint8_t *destination); /* 0x0133d250 */
int32_t debug_memory_write(uint32_t length, uint8_t *destination, const uint8_t *source); /* 0x0133d2bc */
uint32_t diagnostic_parse_record_pointer(uint32_t arg_limit, const char *record); /* 0x0133d328 */
void debug_page_summarize_generations(struct DebugPageSummary *summary); /* 0x0133d4b8 */
int32_t debug_cache_initialize(void); /* 0x0133d5c4 */
void debug_cache_write_back(void); /* 0x0133d708 */
int32_t debug_cache_read_block(void *destination); /* 0x0133d7bc */
int32_t debug_cache_update_records(const void *request); /* 0x0133d814 */
int32_t debug_cache_clear_records(const struct DebugCacheClearRequest *request); /* 0x0133db18 */
void ui_language_query(uint32_t arg0, uint32_t *out_first, uint32_t *out_second); /* 0x0133dd5c */
void record_copy_by_result(uint32_t *record); /* 0x0133dde0 */
void state_pointer_table_install(const void *table); /* 0x0133de8c */
void imgdc_client_attach(void *client); /* 0x0133dfc0 */
uint32_t ui_language_index_remap(uint32_t index); /* 0x0133e2e4 */
uint32_t ui_language_type(uint32_t language); /* 0x0133e36c */
uint32_t ui_language_type_or_default(uint32_t type); /* 0x0133e470 */
int32_t ui_language_type_load_cached(uint32_t type); /* 0x0133e4c0 */
int32_t exif_read_tiff_header(const uint8_t *header, const void *context); /* 0x0133ee78 */
uint32_t exif_write_primary_ifd(void *metadata, uint8_t *output, uint32_t variant); /* 0x0133f20c */
uint32_t exif_write_exif_ifd(void *metadata, uint8_t *output, uint32_t variant); /* 0x0133f2c0 */
uint32_t exif_write_gps_ifd(void *metadata, uint8_t *output, uint32_t variant); /* 0x0133f3c8 */
uint32_t exif_write_thumbnail_ifd(void *metadata, uint8_t *output, uint32_t variant); /* 0x0133f4b4 */
uint32_t exif_write_maker_note(void *metadata, uint8_t *output, uint32_t variant); /* 0x0133f5d4 */
void exif_initialize_writer(uint16_t mode, uint16_t order, uint16_t format, uint64_t unused, uint16_t option); /* 0x01340944 */
uint32_t jpeg_metadata_write_part0(void *metadata, uint8_t *output); /* 0x01340b04 */
uint32_t jpeg_metadata_write_part2(void *metadata, uint8_t *output); /* 0x01340c5c */
uint32_t jpeg_metadata_write_part5(void *metadata, uint8_t *output); /* 0x01340c74 */
void exif_patch_thumbnail_offset(uint32_t value); /* 0x01340ca4 */
void exif_writer_store_delta(uint8_t *record, uint64_t arg1); /* 0x01340d04 */
void exif_patch_thumbnail_length(uint32_t value); /* 0x01340db8 */
void exif_state_patch_offset_and_length(struct exif_writer_state *state, uint32_t offset, uint32_t length); /* 0x01341220 */
int32_t exif_collect_tag_locations(const uint8_t *buffer, uint32_t size, uint8_t order, struct ExifValueLocation *entries, uint32_t tiff_offset, uint32_t ifd0_offset, const struct ExifTagRequest *requests); /* 0x01341290 */
int32_t exif_locate_maker_note_tag_1442(const uint8_t *buffer, uint32_t size, uint32_t unused_w2, struct ExifValueLocation *location, uint32_t tiff_offset, uint32_t ifd0_offset, uint32_t value); /* 0x01341578 */
int32_t exif_parse_and_save_image(const uint8_t *data, uint8_t *workspace, uint32_t size, uint32_t workspace_size, uint8_t keep, int32_t bank); /* 0x01341734 */
int32_t exif_parse_and_save_embedded_image(const uint8_t *data, uint8_t *workspace, uint32_t size, uint32_t workspace_size, uint8_t keep, int32_t bank); /* 0x013418b4 */
int32_t exif_find_saved_tag(uint32_t kind, uint16_t tag, struct ExifFoundTag *found, int32_t bank); /* 0x013424e8 */
uint64_t exif_find_primary_directory_tag(int64_t param_1, uint32_t param_2, uint16_t param_3, int16_t param_4, int32_t *param_5); /* 0x01342664 */
void exif_swap_halfword(uint16_t *value); /* 0x013429b4 */
void exif_swap_word(uint32_t *value); /* 0x013429d8 */
int32_t exif_signature_matches(const uint8_t *source, const char *signature); /* 0x01342a0c */
int32_t exif_copy_value(void *dst, const void *src, int32_t size); /* 0x01342a48 */
int32_t exif_type_size(uint32_t type); /* 0x01342a94 */
void exif_read_directory_entry(int16_t *param_1, uint8_t *param_2, int32_t param_3); /* 0x01342aa8 */
void exif_partition_workspace(int32_t mode, uint8_t *work, uint32_t size, struct exif_parser *parser); /* 0x01342d3c */
void *exif_saved_directory_slots(uint8_t kind, struct exif_parser *parser); /* 0x01343aa4 */
uint8_t *exif_saved_directory_values(uint8_t kind, struct exif_parser *parser); /* 0x01343b14 */
int32_t raf_parse_embedded_image_header(const uint8_t *raf, uint32_t size, struct raf_info *info); /* 0x013479dc */
int32_t raf_parse_file(const uint8_t *raf, uint8_t *work, uint32_t size, uint32_t work_size, uint8_t flag, int32_t mode); /* 0x01348268 */
int32_t reccf_usb_develop_read_entry(const uint8_t *entry, uint64_t size, uint8_t *ctx, uint32_t index); /* 0x01348664 */
uint32_t raf_write_metadata_directory(const uint8_t *values, uint8_t *out, const uint16_t *tags, uint16_t count); /* 0x01348d40 */
int32_t wav_parse_file(const uint8_t *input, uint8_t *work, uint32_t input_size, uint32_t work_size); /* 0x01349148 */
uint32_t codec_copy_byte_swapped_values(struct codec_context *context, const uint8_t *source, uint8_t *destination, uint32_t width, uint32_t count); /* 0x0134a67c */
uint64_t codec_process_chunk_table(struct codec_context *context, const uint8_t *source, uint8_t *destination, const struct codec_chunk_item *table, uint32_t count); /* 0x0134a7d4 */
int32_t codec_find_chunk_tag(struct codec_context *context, const struct codec_chunk_item *item, const uint8_t *buffer, uint32_t limit, uint32_t *offset, uint32_t *length); /* 0x0134aef0 */
int32_t codec_parse_movie_file(const uint8_t *source, uint8_t *work, uint32_t capacity, uint32_t work_size, uint8_t flag, uint32_t mode); /* 0x0134aff4 */
uint32_t codec_write_free_chunk(struct codec_context *context, uint8_t *destination, uint32_t size); /* 0x0134b1f8 */
uint64_t codec_process_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination, const struct codec_chunk_item *item, uint32_t count); /* 0x0134b2e4 */
uint64_t codec_process_movie_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134b4e4 */
uint64_t codec_process_user_data_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134b504 */
void codec_process_movie_tag_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134b524 */
uint64_t codec_process_fujifilm_movie_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134b544 */
uint64_t codec_process_media_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134b660 */
uint64_t codec_process_media_information_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134b680 */
uint64_t codec_process_sample_size_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134b714 */
uint64_t codec_process_avc_sample_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134bb34 */
uint64_t codec_process_avc_configuration_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134bbb0 */
uint64_t codec_process_video_header_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134bc90 */
uint64_t codec_process_media_header_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134bcd0 */
uint64_t codec_process_track_header_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134bcf0 */
uint64_t codec_process_edit_chunk(struct codec_context *context, const uint8_t *source, uint8_t *destination); /* 0x0134bd6c */
int32_t movie_header_write_finish(uint8_t *output, uint32_t *size, struct movie_header_writer *object); /* 0x0134cea8 */
int32_t codec_parse_with_header(uint8_t *source, void *work, int32_t capacity, uint32_t work_size); /* 0x0134d0a4 */
uint8_t *exif_write_short_record(uint8_t *destination, uint16_t tag, uint32_t value); /* 0x0134fba8 */
int32_t exif_write_printim(const uint8_t *source, uint8_t *destination); /* 0x0134fc50 */
const uint8_t *exif_select_ifd_table(int32_t kind); /* 0x0134fd68 */
int32_t exif_ifd_table_count(int32_t kind); /* 0x0134fe2c */
uint32_t exif_write_ifd(uint32_t ifd, uint8_t *record, uint8_t *out, uint8_t *base); /* 0x013503e4 */
void elib_report_error(const char *name); /* 0x01350a90 */
int8_t elib_judge_xmp(const uint8_t *data, uint32_t size, int32_t *mode_out); /* 0x01350b0c */
void elib_xmp_tag_entry(uint32_t kind, uint32_t index, const char **name_out, uint32_t *value_out); /* 0x01350cc0 */
uint32_t heif_process_box(struct heif_box_context *context, const uint8_t *source, uint8_t *destination, const uint8_t *item, uint32_t count); /* 0x01351bb0 */
int32_t heif_parse_file(const uint8_t *data, uint8_t *work, uint32_t size, uint32_t work_size, uint8_t flag, uint32_t mode); /* 0x013524b0 */
int32_t ibuf_handle_open(uint32_t *handle); /* 0x013540ac */
int32_t ibuf_handle_close(uint64_t handle); /* 0x01354188 */
int32_t sensor_tg_write_request_bit(const uint32_t *request); /* 0x01358d5c */
int32_t sensor_tg_write_request_field_pair(const uint32_t *request); /* 0x01359028 */
void sensor_tg_write_request_flag_fields(const uint32_t *request); /* 0x01359b40 */
void ibuf_request_pack(const uint32_t request_a[5], const uint32_t request_b[6], uint32_t out[6]); /* 0x0135b4bc */
int32_t ibuf_dma_address_split(const uint16_t *record, uint64_t address, uint32_t error_tag, uint32_t *low, uint32_t *high); /* 0x0135b928 */
int32_t ibuf_ff974_handle_open(uint32_t handle[2]); /* 0x0135ba18 */
int32_t ibuf_ff974_handle_close(const uint32_t handle[2]); /* 0x0135bae8 */
void ibuf_ff974_enable_bits_set(const uint32_t handle[2], uint32_t enable, uint32_t sources); /* 0x0135bc58 */
int32_t ibuf_device_open(uint32_t index, uint32_t *handle_out); /* 0x01360fe8 */
int32_t ibuf_device_close(uint32_t handle); /* 0x01361070 */
int32_t ibuf_device_stop(uint32_t handle); /* 0x013611cc */
int32_t imgdc_ff973000_device_close(uint32_t handle); /* 0x01365b18 */
int32_t imgdc_ff973000_device_start(uint32_t handle, uint32_t (*callback)(void)); /* 0x01365b78 */
void imgdc_ff973000_device_stop(uint32_t handle); /* 0x01365c3c */
int32_t imgdc_ff950000_finish_command(uint64_t command); /* 0x01366088 */
void hw_log_event(uint32_t source, uint32_t destination, uint32_t procedure, uint32_t category, uint32_t option); /* 0x0136d498 */
void hw_log_ring_reset(void); /* 0x0136d6e4 */
void ibuf_error_report(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x0136d718 */
void ibuf_log_message(const char *text, uint32_t words, const void *payload); /* 0x0136d8c8 */
int32_t sensor_lane_control_write(uint32_t lane, const uint32_t record[10]); /* 0x0136dcf4 */
int32_t sensor_lane_control_read(uint32_t lane, uint32_t record[10]); /* 0x0136de24 */
int32_t sensor_lane_config_write(uint32_t lane, const uint32_t record[9]); /* 0x0136ec5c */
int32_t sensor_lane_config_read(uint32_t lane, uint32_t record[9]); /* 0x0136ed74 */
int32_t sensor_tg_channel_enable_read(uint32_t lane, uint32_t settings[4]); /* 0x0136ef50 */
int32_t sensor_tg_channel_enable_write(uint32_t lane, const uint32_t settings[4]); /* 0x0136efb0 */
int32_t sensor_tg_lane_levels_ff940024_write(uint32_t lane, const uint32_t values[3]); /* 0x0136f4d0 */
void sensor_tg_lane_levels_ff940024_read(uint32_t lane, uint32_t out[3]); /* 0x0136f558 */
int32_t sensor_tg_lane_levels_write(uint32_t lane, const uint32_t values[3]); /* 0x0136f5b4 */
int32_t sensor_tg_channel_mode_write(uint32_t lane, uint32_t channel, const uint32_t settings[2]); /* 0x0136f968 */
int32_t sensor_tg_channel_mode_read(uint32_t lane, uint32_t channel, uint32_t settings[2]); /* 0x0136fa20 */
int32_t sensor_tg_channel_flags_ff940110_write(uint32_t lane, uint32_t channel, const uint32_t values[10]); /* 0x0136fd9c */
void sensor_tg_channel_flags_ff940110_read(uint32_t lane, uint32_t channel, uint32_t out[10]); /* 0x0136feec */
int32_t sensor_tg_channel_flags_write(uint32_t lane, uint32_t channel, const uint32_t values[10]); /* 0x0136ffa0 */
int32_t sensor_tg_channel_select_ff940118_write(uint32_t lane, uint32_t channel, const uint32_t values[4]); /* 0x013701a4 */
void sensor_tg_channel_select_ff940118_read(uint32_t lane, uint32_t channel, uint32_t out[4]); /* 0x01370264 */
int32_t sensor_tg_channel_pair_ff94011c_write(uint32_t lane, uint32_t channel, const uint32_t values[2]); /* 0x013702e8 */
void sensor_tg_channel_pair_ff94011c_read(uint32_t lane, uint32_t channel, uint32_t out[2]); /* 0x01370378 */
int32_t sensor_tg_channel_select_write(uint32_t lane, uint32_t channel, const uint32_t values[4]); /* 0x013703ec */
int32_t sensor_tg_channel_pair_write(uint32_t lane, uint32_t channel, const uint32_t values[2]); /* 0x01370530 */
void processing_group13_register_pack(const uint8_t *in, uint8_t *out); /* 0x01372538 */
void signed_field_clamp(int32_t value, int32_t bits, uint32_t *out); /* 0x01373e04 */
void processing_group10_register_pack(const uint8_t *in, uint8_t *out); /* 0x013740cc */
void processing_group8_register_pack(const uint8_t *in, uint8_t *out); /* 0x013744f4 */
void processing_group1_register_pack(uint8_t *out, const uint8_t *in); /* 0x01374790 */
void processing_group4_register_pack(const uint8_t *in, uint8_t *out); /* 0x01374c50 */
uint32_t processing_tone_curve_find(uint32_t id, uint8_t *exponents, uint16_t *points); /* 0x01375fcc */
void processing_tone_curve_copy_with_fallback(uint32_t id, uint8_t *exponents, uint16_t *points); /* 0x01376178 */
void processing_halfword_table_copy_by_id(uint32_t id, uint32_t mode, uint16_t *halves); /* 0x013761fc */
uint32_t processing_group15_register_pack(uint8_t *out, const uint8_t *in); /* 0x013765c8 */
void hw_image_warp_read_registers(void *buffer); /* 0x01376948 */
void processing_color_stage_any_bit_first_register_pack(const uint8_t *in, uint8_t *out); /* 0x01376968 */
void processing_group14_pack_clamped_13bit(const uint8_t *in, uint8_t *out); /* 0x01376bb4 */
void processing_color_stage_bit0_register_pack(const uint8_t *in, uint8_t *out); /* 0x01376c24 */
void processing_color_stage_bit1_register_pack(const uint8_t *in, uint8_t *out); /* 0x01376cdc */
void processing_color_stage_bit2_register_pack(const uint8_t *in, uint8_t *out); /* 0x01376dd8 */
void processing_color_stage_bit3_register_pack(const uint8_t *in, uint8_t *out); /* 0x0137701c */
void processing_color_stage_bit4_register_pack(const uint8_t *in, uint8_t *out); /* 0x01377190 */
void processing_color_stage_bit5_register_pack(const uint8_t *in, uint8_t *out); /* 0x01377480 */
void processing_color_stage_after_bit5_register_pack(const uint8_t *in, uint8_t *out); /* 0x01377544 */
void processing_color_stage_bit6_register_pack(const uint8_t *in, uint8_t *out); /* 0x0137773c */
void processing_color_stage_bit7_register_pack(const uint8_t *in, uint8_t *out); /* 0x013777d0 */
void processing_color_stage_bit9_register_pack(const uint8_t *in, uint8_t *out); /* 0x013778a4 */
void processing_color_stage_bit10_register_pack(const uint8_t *in, uint8_t *out); /* 0x01377940 */
void processing_color_stage_bit8_register_pack(const uint8_t *in, uint8_t *out); /* 0x01377a2c */
void processing_color_stage_bit14_register_pack(const uint8_t *in, uint8_t *out); /* 0x01377f58 */
void processing_color_stage_bit16_register_pack(const uint8_t *in, uint8_t *out); /* 0x01378090 */
void processing_color_stage_bit17_register_pack(const uint8_t *in, uint8_t *out); /* 0x0137814c */
void processing_color_stage_bit18_register_pack(const uint8_t *in, uint8_t *out); /* 0x013784f4 */
void processing_color_stage_bit13_register_pack(const uint8_t *in, uint8_t *out); /* 0x0137882c */
void processing_color_stage_after_bit13_register_pack(const uint8_t *in, uint8_t *out); /* 0x01378fa4 */
void processing_group14_pack_mode_bits(const uint8_t *in, uint8_t *out); /* 0x01379274 */
void processing_color_stage_any_bit_second_register_pack(const uint8_t *in, uint8_t *out); /* 0x01379304 */
void processing_color_stage_bit19_register_pack(const uint8_t *in, uint8_t *out); /* 0x013793cc */
void processing_group14_register_pack(const uint8_t *in, uint8_t *out); /* 0x0137956c */
uint32_t processing_group5_register_pack(uint8_t *out, const uint8_t *in); /* 0x01379748 */
uint32_t selective_color_register_pack(uint8_t *out, const uint8_t *in); /* 0x01379960 */
void processing_group2_register_pack(uint8_t *out, uint8_t *in); /* 0x0137a780 */
void processing_group7_register_pack(uint8_t *out, const uint8_t *in); /* 0x0137a9a4 */
void processing_group0_register_pack(uint8_t *out, const uint8_t *in); /* 0x0137b018 */
void processing_group11_register_pack(const uint8_t *in, uint8_t *out); /* 0x0137bb1c */
int32_t serial_channel_open(const struct SerialChannelConfig *config, uint32_t mode, uint32_t *handle_out); /* 0x0137e2d4 */
int32_t serial_channel_close(uint32_t handle); /* 0x0137e7e8 */
int32_t serial_channel_start(uint32_t handle, uint8_t settle); /* 0x0137eaf8 */
int32_t serial_channel_stop(uint32_t handle); /* 0x0137ebb4 */
int32_t serial_channel_send(uint32_t handle, uint16_t value); /* 0x0137ed18 */
int32_t serial_channel_receive(uint32_t handle, uint16_t *value); /* 0x0137edcc */
int32_t serial_channel_status(uint32_t handle, uint32_t *status); /* 0x0137f088 */
const struct SerialChannelConfig *serial_channel_config(uint32_t index); /* 0x0137f2a8 */
int32_t timer_handle_release(uint32_t handle); /* 0x013806e4 */
int32_t timer_device_start(uint32_t handle, const struct TimerDeviceStart *config); /* 0x013807dc */
int32_t timer_device_configure(uint32_t handle, const uint32_t *setup); /* 0x01380930 */
int32_t timer_device_stop(uint32_t handle); /* 0x01380f68 */
void timer_device_write_register(uint32_t handle, uint32_t value); /* 0x013811b0 */
int32_t timer_device_read_register(uint32_t handle, uint32_t *value); /* 0x01381260 */
int32_t timer_device_unit_word_read_imgdc(uint32_t handle, uint32_t *value); /* 0x01381408 */
int32_t timer_row_apply_config(uint32_t handle, const uint32_t *config); /* 0x01381654 */
int32_t timer_device_write_word(uint32_t handle, uint32_t value); /* 0x01381854 */
int32_t timer_device_open_interrupt(uint32_t handle, void (*callback)(void), uint32_t mode, uint32_t *device_handle); /* 0x013818d8 */
void lens_ring_session_begin(void); /* 0x01381a80 */
void gpio_config_table_load(void); /* 0x01382344 */
void gpio_pins_mode_apply(uint32_t count, const uint32_t *pins, const uint32_t *values); /* 0x01382690 */
void gpio_pins_flags_write_bank1(uint32_t count, const uint32_t *pins, const uint32_t *values); /* 0x01382894 */
void gpio_pins_flags_write_bank0(uint32_t count, const uint32_t *pins, const uint32_t *values); /* 0x01382948 */
void gpio_pins_read_bits(uint32_t count, const uint32_t *pins, uint32_t *bits); /* 0x013829fc */
uint32_t gpio_pin_valid(uint32_t pin); /* 0x01382b70 */
void gpio_register_write(uint32_t bank, uint32_t port, uint32_t value); /* 0x01382c08 */
void gpio_pin_set_mode(uint32_t pin, uint32_t mode); /* 0x01382d9c */
void gpio_pin_write_bank1(uint32_t pin, int32_t level); /* 0x01382e94 */
void gpio_pin_write_bank0(uint32_t pin, int32_t level); /* 0x01382ee8 */
uint32_t gpio_register_read(uint32_t bank, uint32_t port); /* 0x01382f44 */
uint32_t gpio_pin_read_input(uint32_t pin); /* 0x0138331c */
void uart_tx_dma_done(uint32_t channel); /* 0x013835b0 */
void uart_interrupt_handler(uint32_t channel); /* 0x01383780 */
void init_state_tables(void); /* 0x01383b40 */
void timer_slot_release(uint32_t handle); /* 0x01383dac */
int32_t uart_state_get(uint32_t handle, uint32_t *state); /* 0x01384934 */
void uart_ring_advance(uint32_t handle, uint32_t consume, uint32_t count); /* 0x01384ae8 */
void init_barrier_words(void); /* 0x01384c04 */
int32_t timer_slot_arm(uint32_t handle); /* 0x01384dd0 */
uint32_t uart_ring_read(uint32_t handle, uint8_t *destination, uint32_t max); /* 0x01385030 */
void uart_dma_control_update(uint32_t channel, uint32_t bits, uint32_t enable); /* 0x013852a4 */
int flash_write(uint64_t destination, const void *source, uint32_t size, uint32_t wait); /* 0x013868d4 */
int flash_read(void *destination, uint64_t source, uint32_t size, uint32_t wait); /* 0x01386f70 */
int32_t flash_erase(uint64_t address, uint32_t size, uint32_t wait); /* 0x01386fa0 */
void flash_flag_020577e8_set(uint32_t enable); /* 0x013870dc */
void i2c_channel_isr(uint32_t channel); /* 0x01389474 */
void engine_open(uint32_t profile_index, uint32_t number_a, uint32_t number_b, uint32_t number_c); /* 0x0138b078 */
uint32_t engine_stop(void); /* 0x0138b26c */
uint32_t engine_close(void); /* 0x0138b2cc */
void clarity_engine_submit_request(const uint32_t *request, uint32_t arg1); /* 0x0138b820 */
void imgdc_unit_start(uint32_t handle, void (*callback)(void)); /* 0x0138d4b4 */
int32_t imgdc_unit_stop(uint32_t handle); /* 0x0138d580 */
void imgdc_unit_set_address_a(uint32_t handle, uint64_t value); /* 0x0138d95c */
int32_t copy_device_close(uint32_t handle); /* 0x0138e2f4 */
int32_t copy_device_set_callback(uint32_t handle, void (**callback)(void)); /* 0x0138e9f4 */
int32_t copy_device_stop(uint32_t handle); /* 0x0138f0d0 */
void copy_device_complete_a(uint32_t row_index); /* 0x0138f30c */
void copy_device_complete_b(uint32_t row_index); /* 0x0138f660 */
void copy_device_halt_and_wait(uint32_t handle); /* 0x0138f9b8 */
int32_t copy_device_fill(uint64_t destination, uint32_t value, uint32_t length, void *callback, uint32_t device_kind); /* 0x013908b0 */
uint32_t app_get_section4_header_word08(uint64_t arg0, uint32_t arg1, uint32_t arg2, uint64_t arg3); /* 0x01390b6c */
int32_t copy_device_copy(uint64_t destination, uint64_t source, uint32_t length, void *callback); /* 0x01390b84 */
struct imgdc_device *copy_device_find(uint32_t index); /* 0x0139d644 */
uint32_t timer_device_slot_dispatch(uint32_t slot); /* 0x0139e028 */
int32_t timer_device_open(void *device_pointer, void (*callback)(void), uint32_t *handle); /* 0x013a1130 */
int32_t timer_device_close(uint32_t handle); /* 0x013a1260 */
int32_t timer_device_interrupt_set_masked(uint32_t handle, uint32_t masked); /* 0x013a12dc */
void *timer_device_lookup(uint32_t device_key); /* 0x013a13a0 */
uint32_t hardware_decompression_chunk_ready(void); /* 0x013a13f8 */
void hardware_decompression_chunk_start(void); /* 0x013a1478 */
void hardware_decompression_timer_callback(void); /* 0x013a155c */
void setup_hardware_decompression(uint8_t *destination, uint64_t buffer); /* 0x013a1654 */
void hardware_decompression_dma_callback(uint32_t progress); /* 0x013a17bc */
void finish_hardware_decompression(void); /* 0x013a18e8 */
void hardware_decompression_interrupt_ack(void); /* 0x013a1aa4 */
int32_t driver_allocate_handle(uint32_t index, uint32_t count, uint32_t *handles); /* 0x013a1b34 */
int32_t driver_find_handle(uint32_t handle, uint32_t count, const uint32_t *handles, uint32_t *index_out); /* 0x013a1bb0 */
int32_t driver_free_handle(uint32_t index, uint32_t count, uint32_t *handles); /* 0x013a1bfc */
void hardware_driver_state_clear(void); /* 0x013a3704 */
uint32_t block_device_identify(uint32_t unit, uint32_t *block_size, uint64_t *block_count); /* 0x013a3834 */
uint32_t block_device_recording_start(uint32_t unit, uint32_t flag); /* 0x013a39e4 */
void sd_host_interrupt_handler(uint32_t slot, uint32_t port, uint32_t mode); /* 0x013a615c */
void sdhci_interrupts_clear_and_disable(uint32_t slot, uint32_t port); /* 0x013a8564 */
void sdhci_normal_interrupt_status_clear(uint32_t slot, uint32_t port); /* 0x013a860c */
void sdhci_high_speed_set(uint32_t slot, uint32_t enable); /* 0x013a8960 */
void sdhci_execute_tuning_clear(uint32_t slot); /* 0x013a8b98 */
void sdhci_block_size_set(uint32_t slot, uint64_t size); /* 0x013a8c0c */
void sdhci_cmd_line_reset(uint32_t slot); /* 0x013a8de4 */
void sdhci_data_line_reset(uint32_t slot); /* 0x013a8e54 */
uint32_t sd_slot_pin_status_get(uint32_t slot); /* 0x013a8ee8 */
int32_t sdhci_clock_set(uint32_t slot, uint32_t port, uint32_t speed); /* 0x013a90d8 */
int32_t sdhci_internal_clock_enable(uint32_t slot, uint32_t port); /* 0x013a9260 */
int32_t sdhci_write_protect_pin_get(uint32_t slot, uint32_t *level, uint32_t port); /* 0x013aa07c */
uint32_t sdhci_buffer_read_ready_wait(uint32_t slot); /* 0x013aa0fc */
uint32_t sdhci_tuning_status(uint32_t slot); /* 0x013aa15c */
uint32_t sdhci_uhs2_present_bit29_check(uint32_t slot); /* 0x013aa254 */
uint32_t sdhci_uhs2_present_bit29_get(uint32_t slot, uint32_t *bit); /* 0x013aa2ac */
uint32_t sdhci_uhs2_word_read(uint32_t slot, uint32_t index, uint32_t *value); /* 0x013aa2fc */
uint32_t sdhci_uhs2_word_write(uint32_t slot, uint32_t index, uint32_t value); /* 0x013aa4a4 */
void sdhci_vendor_word_108_set(uint32_t slot, uint32_t value); /* 0x013aaa08 */
int32_t lens_command_prepare(uint32_t channel, uint32_t arg); /* 0x013ad0c4 */
int32_t hw_channel_control(uint32_t kind, uint32_t value); /* 0x013ad234 */
void write_register32_address32(uint32_t address, uint32_t value); /* 0x013b45cc */
void read_masked_register_index0(uint32_t mode, uint32_t *value); /* 0x013b524c */
void word_pair_array_append(void *arg0, uint32_t arg1, uint32_t arg2); /* 0x013b9a9c */
void af_flag_status_post(void); /* 0x013ca9e8 */
void imgdc_register_set_bits(uint64_t address, uint32_t mask); /* 0x013cb900 */
void imgdc_register_clear_bits(uint64_t address, uint32_t mask); /* 0x013cb95c */
uint32_t imgdc_register_read_forward(uint64_t address); /* 0x013cb9b8 */
void output_timer_start(uint32_t channel, uint32_t period, uint32_t alternate); /* 0x013cc1f8 */
void output_alternation_tick(uint32_t output); /* 0x013cc438 */
void output_channel_stop(uint32_t output); /* 0x013cc854 */
void output_configure_channel(uint32_t output, uint32_t mode, uint32_t period, uint32_t alternate_period); /* 0x013cc9a0 */
int32_t serial_uart_transfer(const uint8_t *tx, uint32_t tx_len, uint8_t *rx, uint32_t rx_len); /* 0x013ce2e0 */
int32_t serial_frame_exchange_pair(uint8_t cmd, const uint8_t *data, uint8_t *out1, uint32_t data_len, uint32_t out1_len, uint8_t *out2, uint32_t out2_len); /* 0x013ce650 */
int32_t serial_frame_exchange(uint8_t cmd, const uint8_t *data, uint8_t *out, uint32_t data_len, uint32_t out_len); /* 0x013ce808 */
void serial_register_cache_invalidate(uint32_t group); /* 0x013cec4c */
int32_t serial_register_read(uint32_t reg, uint16_t *value); /* 0x013cf084 */
int32_t serial_register_read_cached(uint32_t reg, uint16_t *value); /* 0x013cf154 */
int32_t usb_port_attached(void); /* 0x013cf244 */
int32_t serial_register_write(uint32_t reg, uint32_t value); /* 0x013cf8a0 */
uint32_t serial_reg40_bit7_latch(uint8_t *bit_out); /* 0x013d104c */
int32_t settings_create_service(void (*error)(void)); /* 0x013d40a8 */
void refresh_0x600_block_or_fill_ff(void); /* 0x013d43d8 */
void timer_stop_and_reset_state(void); /* 0x013d461c */
int32_t calendar_create_wrapper(void *argument); /* 0x013d4748 */
void calendar_read_wrapper(void *fields); /* 0x013d4798 */
void calendar_format_fields(char *text, const uint8_t *fields, uint32_t format); /* 0x013d483c */
void calendar_read_adjust_or_seconds(uint32_t *out); /* 0x013d52a8 */
uint32_t calendar_notify_subscribers(uint32_t mode); /* 0x013d5410 */
void calendar_service_task(void); /* 0x013d559c */
uint32_t calendar_register_subscriber(uint32_t threshold, void (*callback)(uint32_t)); /* 0x013d5a10 */
uint32_t calendar_unregister_subscriber(uint32_t handle); /* 0x013d5a9c */
int32_t calendar_adjust_fields_by_offset(uint32_t direction, const uint8_t *fields, const uint32_t *offset, uint32_t skip_extra_step, uint8_t *out); /* 0x013d5d54 */
int32_t calendar_create_service(void *argument); /* 0x013d5df4 */
int32_t calendar_send_shutdown(void (*stopped)(void)); /* 0x013d5e9c */
int32_t calendar_send_pause(void (*stopped)(void)); /* 0x013d5ef0 */
void calendar_send_resume(void); /* 0x013d5f64 */
int32_t calendar_copy_current(uint8_t *fields); /* 0x013d5fe0 */
void calendar_read_adjusted(uint8_t *fields); /* 0x013d60ac */
void calendar_read_selected(void *fields); /* 0x013d6134 */
int32_t calendar_send_fields(uint32_t task, const uint8_t *fields, uint32_t selector, void (*completion)(uint32_t)); /* 0x013d6184 */
uint32_t calendar_fields_to_seconds(uint64_t fields_value, uint32_t mode, uint32_t *out); /* 0x013d650c */
uint32_t calendar_current_seconds(uint32_t mode, uint32_t *out); /* 0x013d6660 */
void calendar_read_offset(uint32_t *out); /* 0x013d66a8 */
void calendar_read_offset_off_byte(uint32_t *out); /* 0x013d671c */
void calendar_time_change(uint64_t time_of_day); /* 0x013d6d1c */
int32_t eye_sensor_start_task(void); /* 0x013d84b8 */
uint32_t eye_sensor_request_stop(void); /* 0x013d8644 */
void eye_sensor_post_tick(void); /* 0x013d86b8 */
uint32_t eye_sensor_state_test(void); /* 0x013d86e0 */
int32_t unit_variant_source(void); /* 0x013d8888 */
void battery_request_terminate(void (*done)(void)); /* 0x013d89c0 */
int32_t battery_request_stop(void (*done)(void)); /* 0x013d8a6c */
void battery_request_start(void); /* 0x013d8ac0 */
void battery_task_main(const uint64_t *argument); /* 0x013d9fbc */
uint32_t get_02079616_by_index(uint32_t index); /* 0x013da09c */
uint32_t battery_set_tick_count(uint32_t milliseconds, uint64_t value); /* 0x013da124 */
int32_t gpio_sequence_then_set_flag(uint32_t select); /* 0x013da174 */
void i2c_device8_configure_once(void); /* 0x013da388 */
void i2c_device8_write_register_0e(uint16_t value); /* 0x013da538 */
void i2c_device8_read_register_0e(uint16_t *value); /* 0x013da5cc */
void frame_mode_query(uint32_t *out); /* 0x013daab0 */
void compass_timer_period_set(uint32_t mode); /* 0x013dc070 */
int32_t service_create_sampling_task(void); /* 0x013dc104 */
void lens_comm_write_config_table(void); /* 0x013dc1f8 */
uint32_t usb_vbus_attach_gate(void); /* 0x013dc3f4 */
int32_t usb_vbus_attach_mode_get(uint32_t *mode); /* 0x013dc3fc */
int32_t usb_vbus_detach_mode_get(uint32_t *mode); /* 0x013dc408 */
void usb_vbus_detach_hook(void); /* 0x013dc428 */
void lens_dispatch_callback_run(void); /* 0x013dccbc */
void lens_command_mask_table_load(void); /* 0x013dcd90 */
int lens_command_filter(const struct LensPendingRecord *record); /* 0x013dcde4 */
int lens_pending_enqueue(const struct LensPendingRecord *record); /* 0x013dd0a0 */
int lens_pending_dequeue(struct LensPendingRecord *output); /* 0x013dd27c */
int lens_pending_peek(struct LensPendingRecord *output); /* 0x013dd314 */
void lens_task_fail_log(int8_t first, int8_t second, int8_t third); /* 0x013dd388 */
int32_t lens_comm_init(void); /* 0x013dd448 */
void lens_message_send_18d7(uint64_t first, uint64_t second); /* 0x013dd514 */
void lens_message_send_18d8(uint64_t arg); /* 0x013dd588 */
void lens_message_send_18e1(void *arg); /* 0x013dda04 */
void lens_command_send(const uint8_t *record, void (*completion)(uint64_t, const uint16_t *)); /* 0x013ddc64 */
void lens_message_send_18e8(const uint8_t *source, void *arg); /* 0x013ddeac */
void lens_message_send_18f6(const uint16_t *source, void *arg); /* 0x013de770 */
void lens_message_send_18f7(const uint16_t *source, void *arg); /* 0x013dea2c */
void lens_message_send_18ff(const uint8_t *source, void *arg); /* 0x013df004 */
void lens_message_send_1902(const uint8_t *msg, void *arg); /* 0x013df410 */
void lens_message_send_1904(const uint8_t *flags, uint64_t argument); /* 0x013df54c */
void lens_message_send(const uint8_t msg[3], void *arg); /* 0x013df6b4 */
void lens_message_send_1908(const uint8_t *source, void *arg); /* 0x013df76c */
void lens_message_send_190b(const uint8_t *source, void *arg); /* 0x013df8c4 */
void lens_message_send_1910(const uint8_t *source, void *arg); /* 0x013dfcb8 */
void lens_message_send_192a(const uint8_t *source, void *arg); /* 0x013e0cf0 */
void lens_message_send_192f(const uint8_t *source, void *arg); /* 0x013e1048 */
void lens_message_send_1943(const uint8_t *flags, uint64_t argument); /* 0x013e2048 */
void lens_message_send_1935(uint64_t arg); /* 0x013e2304 */
void lens_message_send_1937(uint16_t first, uint64_t second); /* 0x013e2380 */
void lens_comm_state_machine_run(uint32_t state); /* 0x013e23fc */
uint32_t lens_reply_note_current_command(void); /* 0x013e2604 */
uint32_t lens_reply_callback_a_dispatch(void); /* 0x013e2704 */
uint32_t lens_reply_callback_b_dispatch(void); /* 0x013e27c8 */
void lens_reply_decode(const struct LensPendingRecord *record, uint32_t mode, const uint8_t *response); /* 0x013e2bb0 */
uint32_t lens_reply_dispatch(void); /* 0x013e33d4 */
uint32_t lens_reply_decode_current(void); /* 0x013e355c */
uint32_t lens_command_build(void); /* 0x013e35cc */
int lens_frame_enqueue(const struct LensTransmitFrame *frame); /* 0x013e3d24 */
int lens_frame_dequeue(struct LensTransmitFrame *frame); /* 0x013e3de0 */
void lens_comm_error_log(int8_t first, int8_t second, int8_t third); /* 0x013e3e74 */
uint32_t lens_rx_frame_validate_5(void); /* 0x013e3f1c */
uint32_t lens_rx_frame_validate_8(void); /* 0x013e432c */
void lens_comm_fail_log(int8_t first, int8_t second, int8_t third); /* 0x013e4730 */
void lens_transmit_advance(uint32_t state); /* 0x013e47d8 */
void lens_rx_word_complete(void); /* 0x013e496c */
void lens_tx_drain(void); /* 0x013e49e0 */
void lens_frame_build(uint32_t command, uint32_t priority); /* 0x013e4afc */
void lens_tx_request_event_0b(const uint8_t *request, uint64_t context); /* 0x013e4be4 */
void lens_tx_request_event_0c(uint64_t head, uint32_t flag, uint64_t arg); /* 0x013e4cf4 */
void lens_link_mode_select(uint32_t flag); /* 0x013e4dcc */
void lens_timer_expired(void); /* 0x013e4e40 */
int32_t lens_comm_bring_up(void); /* 0x013e4f00 */
uint32_t lens_timer_start(void); /* 0x013e4fd4 */
uint32_t lens_timer_start_by_mode(void); /* 0x013e5090 */
void lens_serial_transfer_start(uint32_t length); /* 0x013e52d8 */
uint32_t lens_reply_word_send(void); /* 0x013e5380 */
uint32_t lens_status_word_send(void); /* 0x013e5490 */
uint32_t lens_pattern_word_send(void); /* 0x013e5524 */
uint32_t lens_tx_frame_stage(void); /* 0x013e56e0 */
int32_t lens_power_cycle_wait_event_4(void); /* 0x013e5b08 */
int32_t service_create_lensdata_task(void); /* 0x013e6e14 */
void lens_id_read_config(uint8_t id[8]); /* 0x013e7e40 */
void lens_id_bytes_read_12(uint8_t *out); /* 0x013e80cc */
uint32_t lens_link_entry_transition(uint32_t entry, uint8_t a, uint8_t b); /* 0x013e84c0 */
void lens_comm_service_step(void); /* 0x013e8da0 */
int32_t lens_comm_reset(void); /* 0x013e8f70 */
int32_t queue_message_post(uint16_t id, const void *payload, uint32_t payload_size); /* 0x013ea8d4 */
int32_t lens_comm_record_read(uint8_t record[0x5c]); /* 0x013ecbd4 */
uint32_t lens_comm_state_read(void); /* 0x013ecc30 */
int32_t queue_message_post_checked(uint16_t id, const void *payload, uint32_t payload_size); /* 0x013ecd58 */
uint32_t lens_comm_state_get(void); /* 0x013ed338 */
int32_t lens_comm_status_flag_reply_get(uint8_t *flag, uint8_t reply[3]); /* 0x013ed608 */
void lens_comm_status_subbyte_get(uint8_t *out); /* 0x013ed7f0 */
uint32_t device_info_copy(uint8_t block[0x80]); /* 0x013edd58 */
uint32_t lens_comm_value_read(uint16_t *out); /* 0x013ee368 */
void lens_comm_cached_byte_get(uint8_t *out); /* 0x013ee5b4 */
int32_t platform_status_word24_get(uint32_t *out); /* 0x013ee988 */
void lens_comm_status_byte_read(uint8_t *out); /* 0x013eeaac */
uint32_t af_lens_id_table_contains(uint32_t *listed); /* 0x013eead8 */
int32_t af_lens_id_table_lookup(uint8_t out[4]); /* 0x013eeb70 */
void lens_limit_table_update(void); /* 0x013f3560 */
int32_t gpio_pin_write_expander(uint32_t handle, uint32_t level); /* 0x013fe33c */
void power_ic_read_field(uint32_t key, uint32_t *value); /* 0x013fe454 */
uint8_t lens_state_byte_current(void); /* 0x014002d8 */
uint8_t lens_state_byte_c(void); /* 0x01400300 */
uint8_t lens_state_byte_b(void); /* 0x0140030c */
void service_forward(uint32_t *word); /* 0x0140079c */
int32_t keytimer_worker_start(void); /* 0x01405f88 */
int32_t hot_shoe_flash_serial_transfer(const uint8_t *transmit, uint8_t *receive, uint32_t transmit_length, uint32_t receive_length); /* 0x01406bac */
int32_t hot_shoe_flash_command_80(void); /* 0x01407028 */
int32_t hot_shoe_flash_command_85(void); /* 0x0140713c */
int32_t hot_shoe_flash_command_transfer_all(void); /* 0x014072c4 */
int32_t hot_shoe_flash_command_81(void); /* 0x01407454 */
int32_t hot_shoe_flash_update_file(void); /* 0x014074b0 */
int32_t exposure_body_kind(void); /* 0x01407ebc */
int32_t hot_shoe_flash_worker_start(void); /* 0x01407f54 */
void hot_shoe_flash_worker_task(void); /* 0x0140b588 */
void built_in_flash_service_task(const uint32_t *argument); /* 0x0140bd14 */
int32_t built_in_flash_switch_trickle_to_check(const struct built_in_flash_charge_configuration *configuration); /* 0x0140ca08 */
int32_t built_in_flash_switch_trickle_to_quick(const struct built_in_flash_charge_configuration *configuration); /* 0x0140cca8 */
int32_t built_in_flash_switch_trickle_to_record(const struct built_in_flash_charge_configuration *configuration); /* 0x0140d3cc */
int32_t built_in_flash_switch_trickle_to_calculation(const struct built_in_flash_charge_configuration *configuration); /* 0x0140d994 */
int32_t built_in_flash_switch_trickle_to_light(const struct built_in_flash_charge_configuration *configuration); /* 0x0140dfa0 */
int32_t built_in_flash_interrupt_trickle_for_jig(const struct built_in_flash_charge_configuration *configuration); /* 0x0140e3b0 */
void built_in_flash_log_embargo(const uint32_t *argument); /* 0x0140f04c */
void built_in_flash_report_timer_expired(void); /* 0x0140f09c */
void built_in_flash_quick_timer_expired(void); /* 0x0140f0d8 */
void built_in_flash_record_timer_expired(void); /* 0x0140f18c */
void built_in_flash_calculation_timer_expired(void); /* 0x0140f1c8 */
void built_in_flash_check_timer_expired(void); /* 0x0140f204 */
void built_in_flash_jig_timer_expired(void); /* 0x0140f240 */
int32_t built_in_flash_arm_report_timer(const struct built_in_flash_charge_configuration *configuration); /* 0x0140f284 */
int32_t built_in_flash_cancel_trickle_timer(void); /* 0x0140f3c0 */
int32_t built_in_flash_arm_check_timer(const struct built_in_flash_charge_configuration *configuration); /* 0x0140f5c0 */
int32_t built_in_flash_save_charge_request(void); /* 0x0140f70c */
void built_in_flash_read_output_status(uint32_t *status, const struct built_in_flash_charge_configuration *configuration); /* 0x0140f768 */
void built_in_flash_reset_retry_count(const struct built_in_flash_charge_configuration *configuration); /* 0x0140f7ec */
int32_t built_in_flash_start_quick_timer(const struct built_in_flash_charge_configuration *configuration); /* 0x0140f810 */
int32_t built_in_flash_start_record_timer(const struct built_in_flash_charge_configuration *configuration); /* 0x0140f954 */
int32_t built_in_flash_start_calculation_timer(const struct built_in_flash_charge_configuration *configuration); /* 0x0140f9cc */
int32_t built_in_flash_start_jig_timer(const struct built_in_flash_charge_configuration *configuration); /* 0x0140fa44 */
int32_t built_in_flash_start_charge_pulses(const struct built_in_flash_charge_configuration *configuration, uint8_t level); /* 0x0140fac8 */
int32_t built_in_flash_start_discharge_pulses(const struct built_in_flash_charge_configuration *configuration, uint8_t level); /* 0x0140fb84 */
void built_in_flash_stop_discharge_pulses(void); /* 0x0140fcc4 */
int32_t built_in_flash_validate_charge_level(const struct built_in_flash_charge_configuration *configuration, int32_t charge_mode); /* 0x0140fd24 */
void built_in_flash_stop_charge_pulses(void); /* 0x01410074 */
void built_in_flash_stop_output(void); /* 0x014100ac */
int32_t built_in_flash_finish_check_charge(uint32_t *status, const struct built_in_flash_charge_configuration *configuration); /* 0x014100d4 */
int32_t built_in_flash_stop_quick_charge(void); /* 0x01410100 */
int32_t built_in_flash_stop_trickle_charge(void); /* 0x01410128 */
int32_t built_in_flash_stop_light_charge(void); /* 0x014101cc */
int32_t built_in_flash_stop_jig_charge(void); /* 0x014101f4 */
int32_t built_in_flash_start_output(const struct built_in_flash_charge_configuration *configuration, uint8_t level); /* 0x0141021c */
int32_t built_in_flash_start_check_charge(const struct built_in_flash_charge_configuration *configuration); /* 0x014102ac */
int32_t built_in_flash_start_quick_charge(const struct built_in_flash_charge_configuration *configuration); /* 0x01410308 */
int32_t built_in_flash_start_record_charge(const struct built_in_flash_charge_configuration *configuration); /* 0x0141076c */
int32_t built_in_flash_start_calculation_charge(const struct built_in_flash_charge_configuration *configuration); /* 0x01410804 */
int32_t built_in_flash_start_jig_output(const struct built_in_flash_charge_configuration *configuration, uint8_t level); /* 0x01410c20 */
int32_t built_in_flash_start_jig_configuration(const struct built_in_flash_charge_configuration *configuration); /* 0x01410c90 */
void built_in_flash_pulse_timer_tick(void); /* 0x01410ce0 */
int32_t built_in_flash_create_service_task(uint64_t context); /* 0x01411180 */
void af_timer_handles_delete(void); /* 0x014118e0 */
int32_t dotlcd_create_task(void (*error)(void)); /* 0x01413128 */
int32_t touch_panel_create_task_forward(uint64_t argument); /* 0x014145ac */
void touch_panel_task_main(void (**param_1)(void)); /* 0x01414ef4 */
int32_t touch_panel_create_task(void (*error)(void)); /* 0x01415554 */
uint32_t touch_panel_report_read(uint32_t arg0, uint32_t arg1, uint8_t *out, uint8_t *out_length); /* 0x014158f4 */
struct imgdc_device *imgdc_device_handle(uint32_t index); /* 0x01417eac */
void imgdc_channel_switch(const uint32_t *request, void (*done)(void)); /* 0x014181cc */
void imgdc_channel_mode_set(uint32_t mode); /* 0x01418900 */
int32_t imgdc_status_snapshot_read(uint32_t out[10]); /* 0x01418c84 */
void imgdc_osd_work_area_set(uint32_t *handle, uint32_t index, const struct osd_work_rect *rect); /* 0x01418f48 */
void imgdc_osd_layer_set(uint32_t *handle, uint32_t index, const struct imgdc_osd_layer_desc *desc); /* 0x0141938c */
void imgdc_osd_flag_set(uint32_t *handle, uint32_t selector, uint32_t value); /* 0x014194bc */
void imgdc_field_0x10ec_set(uint32_t *handle, uint32_t value); /* 0x01419f58 */
void imgdc_color_offset_set(uint32_t *handle, uint32_t value); /* 0x01419fc8 */
int32_t imgdc_route_config_set(uint32_t index, uint32_t a, uint32_t b, uint32_t c, uint32_t d); /* 0x0141a060 */
int32_t imgdc_mode_run(uint32_t first, uint32_t second, void (*callback)(uint32_t, uint32_t)); /* 0x0141a4cc */
void imgdc_mode_sync_run(uint32_t first, uint32_t second, uint32_t flag, void (*callback)(void)); /* 0x0141a538 */
void imgdc_mode_id_get(uint32_t device, uint32_t *out); /* 0x0141a6f0 */
void imgdc_event_post(uint32_t index, uint64_t callback); /* 0x0141a79c */
void imgdc_channel_attach(uint32_t first, uint32_t second, void (*handler)(void)); /* 0x0141aa84 */
void imgdc_mode_update(uint32_t *request); /* 0x0141bcfc */
int32_t graphic_create_task(void); /* 0x0141bf60 */
void lcdc_osd_work_area_set(uint8_t *ctx, uint32_t index, const struct osd_work_rect *rect); /* 0x0142ab6c */
int32_t create_lcdevf_task(void (*error)(void)); /* 0x014333d4 */
void lcdevf_task_main(const uint64_t *argument); /* 0x0143475c */
void timer_slot_callback_clear(uint32_t group, uint32_t channel); /* 0x01434edc */
int32_t timer_slot_callback_add(const struct timer_slot_request *request, uint32_t *out); /* 0x014352d4 */
void tracking_task(void); /* 0x0143a884 */
int32_t tracking_create_task(void (*error)(void)); /* 0x0143b050 */
int32_t create_hdmi_task(void (*error)(void)); /* 0x0143c058 */
void vglib_install_osd_buffers(int32_t param_1, uint16_t *param_2, uint64_t param_3, uint64_t param_4, uint64_t param_5, uint32_t param_6); /* 0x014760dc */
int32_t vglib_present_osd(uint32_t param_1, uint32_t param_2); /* 0x01476300 */
int32_t vglib_create_task(void); /* 0x01476bc8 */
int32_t fixed10_cosine_degrees(uint32_t degrees); /* 0x0147ed50 */
void sound_service_worker(void); /* 0x0147fe2c */
int32_t sound_create_service_tasks(void); /* 0x0147fe3c */
int32_t resize_engine_configure(const void *configuration); /* 0x01483ee4 */
int32_t resize_engine_configure_pair(const uint8_t *block, const uint8_t *config_a, const uint8_t *config_b); /* 0x014840c8 */
void resize_engine_wait_status(void); /* 0x01484d48 */
int32_t resize_engine_read_errors(uint16_t *errors); /* 0x01484e04 */
void resize_engine_program_fields(void); /* 0x01484eb0 */
int32_t resize_engine_submit(const uint64_t planes[4], void (*completion)(int32_t status), uint32_t options); /* 0x01484f0c */
int32_t resize_engine_begin(void); /* 0x014850b8 */
int32_t resize_engine_end(void); /* 0x01485150 */
int32_t imgdc_stop_read_status(uint32_t *out); /* 0x01486e58 */
uint32_t audio_status_get(uint64_t status_out); /* 0x0148737c */
void diag_code_set_and_dump(uint32_t code); /* 0x0148a9f8 */
void audio_zoom_create_task(void (*ready)(void), void (*failure)(void)); /* 0x0148bf34 */
int32_t timer_start_impl(const struct timer_service_block *block, uint32_t *handle_out); /* 0x0148c748 */
int32_t timer_stop_impl(uint32_t handle); /* 0x0148c8fc */
int32_t delay_worker_start(uint64_t argument); /* 0x0148cb58 */
int32_t timer_start_notify(uint64_t map_word, uint64_t context); /* 0x0148cc28 */
int32_t software_timer_start(uint32_t ms, uint32_t periodic, void (*callback)(uint32_t handle), uint32_t *handle); /* 0x0148ce20 */
int32_t timer_delete_impl(uint32_t handle); /* 0x0148d044 */
uint32_t clock_tick_count_get(void); /* 0x0148d4f4 */
void atomic_list_push(uint64_t *head, void *node); /* 0x0148d700 */
int32_t pool_slot_acquire(const struct SlotPool *pool, void **slot_out); /* 0x0148d7c8 */
void pool_slot_release(const struct SlotPool *pool, uint8_t *slot); /* 0x0148d838 */
int32_t hw_image_timer_create_task(uint32_t object_id, void *arg1, void (*callback)(void)); /* 0x0148da18 */
int32_t beep_create_task(void (*failure)(void)); /* 0x01491bac */
uint32_t config_map_key(uint32_t key); /* 0x01491dd0 */
uint32_t config_read_byte(uint32_t key); /* 0x01491e5c */
uint32_t config_default_identity(void); /* 0x01491f14 */
void config_write_byte(uint64_t param_1, uint8_t param_2); /* 0x01492040 */
uint8_t read_config_byte(uint64_t param_1); /* 0x014920fc */
uint32_t read_config_halfword(int32_t param_1); /* 0x01492110 */
uint32_t read_config_24bit(uint32_t key); /* 0x01492144 */
uint32_t read_config_word(uint32_t key); /* 0x01492178 */
int8_t read_config_signed_byte(uint64_t param_1); /* 0x014921a8 */
int16_t read_config_halfword_alt(uint64_t param_1); /* 0x014921bc */
const uint8_t *config_data_pointer(uint32_t key); /* 0x01492214 */
uint32_t configuration_copy_text_16f(char *output); /* 0x0149232c */
uint32_t configuration_copy_text_15c(char *output); /* 0x01492368 */
int32_t config_save_range(uint32_t param_1, uint32_t param_2); /* 0x014924b0 */
int32_t config_save_all(void); /* 0x014924d8 */
int32_t storage_block_read(uint32_t block, uint32_t count, void *destination); /* 0x014928e0 */
int32_t flashloader_read_blocks(uint32_t block_address, uint32_t block_count, uint8_t *buffer, void (*callback)(uint32_t done)); /* 0x01492a6c */
int32_t storage_erase_blocks(uint32_t block, uint32_t count); /* 0x01492b7c */
int32_t flashloader_action0(void); /* 0x01492e88 */
void storage_dma_write(const void *buffer, uint32_t offset, uint32_t bytes); /* 0x01494f5c */
void storage_erase_dma_region(void); /* 0x01494fa0 */
void storage_query_kind5(uint32_t slot, uint64_t *address, uint32_t *length); /* 0x0149545c */
int32_t storage_read_kind5(uint64_t address, void *destination); /* 0x01495578 */
int32_t config_flash_commit_range(int64_t param_1, uint32_t param_2, uint64_t param_3); /* 0x0149566c */
int32_t profile_export_bytes(void *output, uint32_t length, uint32_t offset); /* 0x01498144 */
int32_t frame_rate_default_selector(void); /* 0x01498a04 */
int32_t cpu_start_execution_tasks(uint64_t argument); /* 0x0149b7a8 */
uint32_t af_publish_tag_records(const struct af_tag_record *records, uint16_t count); /* 0x0149c83c */
void thermal_sensor_table_copy(uint16_t *param_1); /* 0x014a575c */
uint32_t usbh_task_stop(void); /* 0x014bea98 */
void rtos_error_hook(int32_t status); /* 0x014c4da4 */
int32_t critical_section_flag_add(int32_t delta); /* 0x014c4dc4 */
uint64_t critical_section_enter(void); /* 0x014c4e28 */
void critical_section_exit(uint64_t state); /* 0x014c4ec0 */
int32_t rtos_task_create(const struct AfTaskCreateRequest *request); /* 0x014c5034 */
int32_t rtos_task_delete(int32_t task_id); /* 0x014c52e8 */
int32_t rtos_task_word_set(uint32_t task, int32_t value); /* 0x014c53b8 */
int32_t rtos_task_word_get(uint32_t task, int32_t *out); /* 0x014c5424 */
uint32_t rtos_current_task_number(void); /* 0x014c5544 */
uint32_t rtos_task_sleep(uint32_t value); /* 0x014c5558 */
int32_t rtos_current_task_semaphore_wait(void); /* 0x014c565c */
int32_t rtos_task_semaphore_flush(int32_t task, int32_t *pending); /* 0x014c5778 */
uint32_t rtos_event_wait_impl(uint32_t event, void *reply, uint32_t timeout); /* 0x014c594c */
int32_t rtos_event_flags_wait(uint32_t mask, uint32_t *flags, int32_t timeout); /* 0x014c59d8 */
int32_t rtos_event_flags_set(uint32_t id, uint32_t bits); /* 0x014c5a64 */
int32_t rtos_current_task_request_clear(void); /* 0x014c5ae0 */
int32_t rtos_current_task_request(int32_t argument); /* 0x014c5b38 */
int32_t rtos_mutex_try_take(uint32_t lock); /* 0x014c5ca4 */
int32_t rtos_mutex_take(uint32_t lock, int32_t timeout); /* 0x014c5d00 */
int32_t rtos_mutex_release(uint32_t lock); /* 0x014c5d60 */
int32_t rtos_queue_create(uint32_t queue_id, const uint32_t parameters[2]); /* 0x014c5ddc */
int32_t rtos_queue_send(uint32_t queue, const void *packet); /* 0x014c6154 */
int32_t rtos_queue_poll(uint32_t queue, struct RtosQueueMessageOut *buffer); /* 0x014c62d8 */
int rtos_queue_receive(uint64_t queue, void *descriptor, int timeout); /* 0x014c6384 */
void ui_notification_period_get(uint32_t *period); /* 0x014c65b8 */
void busy_wait(uint32_t delay); /* 0x014c65f4 */
void kernel_get_tick(uint32_t *tick); /* 0x014c66a8 */
uint32_t kernel_tick_elapsed(uint32_t since); /* 0x014c66c0 */
int32_t get_time_ms(uint32_t *out); /* 0x014c6710 */
int32_t rtos_task_terminate_checked(int32_t task_id); /* 0x014c6ba4 */
void rtos_service_37_wait(uint64_t timeout); /* 0x014c6e24 */
int32_t rtos_task_info_read(uint32_t task_id, struct rtos_task_info *info); /* 0x014c7010 */
int32_t rtos_mutex_create_checked(int32_t mutex_id, uint32_t attribute, uint32_t ceiling_count); /* 0x014c77f4 */
int32_t rtos_mutex_lock_by_timeout(uint32_t mutex_id, uint64_t timeout); /* 0x014c78ec */
int32_t rtos_mutex_info_read(uint32_t mutex_id, uint32_t *owner_task_id, uint32_t *first_waiter_task_id); /* 0x014c792c */
uint32_t rtos_alarm_create_or_validate(uint32_t id, uint64_t param_2, uint64_t param_3); /* 0x014c80f0 */
uint32_t rtos_cyclic_create_or_validate(uint32_t id, uint64_t param_2, uint64_t param_3, uint64_t param_4); /* 0x014c8244 */
uint32_t rtos_cyclic_info_read(uint32_t id, uint32_t *active, uint64_t *next_time); /* 0x014c82fc */
uint64_t lens_critical_enter(void); /* 0x014c8404 */
uint64_t lens_critical_exit(uint64_t arg0); /* 0x014c8418 */
uint32_t spinlock_acquire(struct spinlock_request *request, uint32_t critical, uint32_t track_task); /* 0x014c842c */
void word_clear_barrier(uint32_t *word); /* 0x014c853c */
void word_clear_dmb_barrier(uint32_t *word); /* 0x014c8574 */
uint32_t lens_ring_lock(uint32_t *word); /* 0x014c8584 */
void lens_ring_unlock(uint32_t * word, uint32_t token); /* 0x014c85b0 */
int32_t compare_and_swap64(uint64_t *address, uint64_t expected, uint64_t desired); /* 0x014c86f4 */
void memory_window_sync_read(uint64_t param_1); /* 0x014c8a4c */
uint32_t cache_clean(uint64_t arg0, uint64_t arg1); /* 0x014c8b10 */
int32_t mmu_map_region_and_clean(uint64_t address, uint64_t bytes, uint32_t attributes); /* 0x014c8b50 */
void bus_sync_registers_by_mask(uint32_t mask); /* 0x014c8c30 */
int32_t parse_decimal_byte(uint8_t *output, const char *text, uint32_t length); /* 0x014c8dbc */
int32_t parse_decimal_halfword(uint16_t *output, const char *text, uint32_t length); /* 0x014c8e38 */
int32_t string_parse_uint(uint32_t *out, const char *text, uint32_t max_digits); /* 0x014c8ea4 */
char *string_copy(char *destination, const char *source); /* 0x014c9058 */
void string_copy_bounded(char *dst, const char *src, uint32_t limit); /* 0x014c9074 */
char *string_append_impl(char *destination, const char *source); /* 0x014c90b8 */
char *string_append_limited(char *destination, const char *source, uint32_t limit); /* 0x014c90dc */
const char *string_first_difference_forward(const char *text, const char *pattern); /* 0x014c912c */
int32_t ascii_upper(int32_t character); /* 0x014c91bc */
int32_t strings_equal_ignore_case(const char *left, const char *right); /* 0x014c91d0 */
const char *string_mismatch_n(const char *a, const char *b, uint32_t n); /* 0x014c9258 */
uint64_t string_mismatch_n_ignore_case(int8_t *param_1, int8_t *param_2, int32_t param_3); /* 0x014c92c0 */
uint32_t string_length(const char *string); /* 0x014c9380 */
char *string_next_token(char *text, uint32_t delimiter); /* 0x014c9450 */
void memory_copy_bytes(void *dst, const void *src, uint32_t n); /* 0x014c9564 */
void memory_fill_words(uint32_t *dst, uint32_t word, uint32_t count); /* 0x014c9734 */
void memory_fill_zero(uint8_t *dst, uint8_t value, uint32_t size); /* 0x014c9754 */
int32_t log_task_prefix(char *out, uint32_t value, uint32_t length, uint32_t flags); /* 0x014c97b4 */
const uint8_t *memory_compare_impl(const void *a, const void *b, uint32_t size); /* 0x014c98f0 */
void generic_sort_impl(void *base, int32_t count, int32_t element_bytes, void *keys, int32_t key_bytes, int32_t (*compare)(void *, void *, void *, void *), void (*swap)(void *, void *, void *, void *)); /* 0x014c9a28 */
uint32_t cubic_fit_prepare(uint32_t, const float *, const float *, float *, float *, float *, float *); /* 0x014ca338 */
float cubic_fit_evaluate(uint32_t, const float *, const float *, const float *, const float *, const float *, float); /* 0x014ca7b8 */
uint32_t interface_calendar_to_seconds(const struct CalendarRecord *calendar); /* 0x014ca954 */
void base64_encode_into_buffer(const uint8_t *input, uint32_t length, uint8_t *output, uint32_t *written); /* 0x014caa94 */
uint64_t ring_buffer_used(const struct ring_buffer *buffer); /* 0x014cadac */
uint64_t ring_buffer_write(struct RingBuffer *ring, const uint8_t *source, uint64_t count); /* 0x014cae10 */
uint64_t ring_read_ptr(void *arg0); /* 0x014caee8 */
void ring_consume(int64_t param_1, uint64_t param_2); /* 0x014caef8 */
void ring_compact(uint64_t *param_1); /* 0x014caf50 */
uint64_t ring_is_empty(uint64_t arg0); /* 0x014cb054 */
uint64_t ring_used(uint64_t arg0); /* 0x014cb068 */
unsigned long adler32_combine_(unsigned long adler1, unsigned long adler2, long len2); /* 0x014cb378 */
unsigned long adler32_z(unsigned long adler, const uint8_t *buf, uint64_t len); /* 0x014cb44c */
uint64_t adler32_size32(uint64_t checksum, const uint8_t *data, uint32_t size); /* 0x014cb7f0 */
uint64_t gf2_matrix_times(uint64_t *param_1, uint64_t param_2); /* 0x014cb830 */
void gf2_matrix_square(unsigned long *square, const unsigned long *mat); /* 0x014cb864 */
unsigned long crc32_z(unsigned long crc, const uint8_t *buf, uint64_t len); /* 0x014cb99c */
uint32_t crc32_size32(uint32_t checksum, const uint8_t *data, uint32_t size); /* 0x014cbca8 */
void putShortMSB(void *arg0, uint32_t arg1); /* 0x014cbe00 */
unsigned int longest_match(struct internal_state *s, unsigned int cur_match); /* 0x014cbe30 */
void fill_window(struct internal_state *s); /* 0x014cc0c4 */
uint64_t deflateInit_(uint64_t arg0, uint32_t arg1, uint64_t arg2, uint32_t arg3); /* 0x014cd914 */
uint64_t inflateInit_(uint64_t arg0, uint64_t arg1, uint32_t arg2); /* 0x014cf4c4 */
void init_block(struct internal_state *s); /* 0x014d3104 */
void pqdownheap(int64_t param_1, int64_t param_2, int32_t param_3); /* 0x014d315c */
void scan_tree(struct internal_state *s, struct ct_data_s *tree, int max_code); /* 0x014d3248 */
void send_tree(struct internal_state *s, struct ct_data_s *tree, int max_code); /* 0x014d3364 */
void bi_flush(struct internal_state *s); /* 0x014d42c0 */
void bi_windup(struct internal_state *s); /* 0x014d4348 */
void _tr_init(struct internal_state *s); /* 0x014d43b8 */
void _tr_stored_block(struct internal_state *s, uint8_t *buf, unsigned long stored_len, int last); /* 0x014d4410 */
void _tr_flush_bits(uint64_t arg0); /* 0x014d455c */
void _tr_align(struct internal_state *s); /* 0x014d4570 */
void _tr_flush_block(struct internal_state *s, uint8_t *buf, unsigned long stored_len, int last); /* 0x014d4670 */
uint64_t zcalloc(uint64_t arg0, uint32_t arg1, uint32_t arg2); /* 0x014d4d48 */
int compress2(uint8_t *dest, unsigned long *destLen, const uint8_t *source, unsigned long sourceLen, int level); /* 0x014d4d78 */
uint32_t compress(uint64_t arg0, uint32_t arg1, uint32_t arg2, uint64_t arg3); /* 0x014d4e70 */
int uncompress2(uint8_t *dest, unsigned long *destLen, const uint8_t *source, unsigned long *sourceLen); /* 0x014d4ea0 */
int uncompress(uint8_t *dest, unsigned long *destLen, const uint8_t *source, unsigned long sourceLen); /* 0x014d500c */
int32_t zlib_compress_size32(void *output, uint64_t *output_size, const void *input, uint32_t input_size); /* 0x014d5028 */
int32_t zlib_uncompress_size32(void *output, uint64_t *output_size, const void *input, uint32_t input_size); /* 0x014d5040 */
void event_log_mark(uint32_t param_1); /* 0x014d5260 */
void diagnostic_check_trigger(int32_t category, int32_t value); /* 0x014d53a0 */
void diagnostic_stream_driver_error(uint32_t unused, uint32_t error); /* 0x014d53d4 */
void diagnostic_report_selected_driver_error(int32_t category, int32_t value); /* 0x014d546c */
void diagnostic_report_command_event(int32_t category, int32_t value); /* 0x014d5908 */
uint16_t log_event_level_lookup(uint32_t code); /* 0x014d75ec */
void diagnostic_stream_pad_marker(uint32_t param_1, uint32_t param_2); /* 0x014d7684 */
void diagnostic_append_stream_event(const struct diagnostic_stream_event *event); /* 0x014d7700 */
void diagnostic_append_stream_text(uint8_t category, const char *text); /* 0x014d78d8 */
int32_t flashloader_wait_overlay(uint32_t overlay, uint32_t mask); /* 0x014d7bd4 */
int32_t flashloader_overlay_for_address(uint64_t address); /* 0x014d7d10 */
int32_t elfloader_initialize(void); /* 0x014d8250 */
void flashloader_wait_for_address(struct flashloader_fault_context *context); /* 0x014d82d0 */
int32_t flashloader_initialize_wrapper(uint64_t argument); /* 0x014d836c */
void flashloader_task(const uint64_t *argument); /* 0x014d8408 */
int32_t flashloader_initialize(uint64_t argument); /* 0x014d8848 */
const struct flashloader_section *get_section_descriptor(uint32_t id); /* 0x014d8be0 */
struct flashloader_loaded_descriptor *flashloader_loaded_descriptor(void); /* 0x014d8c28 */
struct flashloader_loaded_segment *flashloader_completion_overlay(uint32_t overlay); /* 0x014d8c34 */
void cpu_exception_report(uint32_t context, uint32_t value); /* 0x014d8dd0 */
void cpu_exception_callback_set(void *work_pool); /* 0x014d957c */
void cpu_driver_notice(void); /* 0x014d95dc */
void cpu_driver_initialize_subsystems(void); /* 0x014d9664 */
int32_t device_notification_append_history(const struct DeviceNotificationPacket *input); /* 0x014d9d00 */
int32_t device_apply_short_request(const struct DeviceShortRequest *request); /* 0x014d9eb0 */
int32_t dispatch_device_notification(const struct DeviceNotificationPacket *event); /* 0x014da0e8 */
void ui_sys_passphrase_generate(void); /* 0x014db298 */
void config_snapshot_build(uint8_t *r); /* 0x014db3f8 */
uint32_t record_trace_column_sum(uint32_t column); /* 0x014e26a0 */
uint32_t record_memory_table_value_0(void); /* 0x014e2fc4 */
void record_trace_update_input_text(void); /* 0x014e2fe8 */
uint32_t record_memory_table_value_1(void); /* 0x014e326c */
uint32_t record_memory_selection(uint32_t index); /* 0x014e3290 */
void record_trace_dump_state(void); /* 0x014e33d4 */
void record_remove_primary_capture(uint32_t key); /* 0x014e3cb8 */
void record_build_work_block(uint32_t *record, uint32_t state_value, uint8_t *work_block, uint32_t arg3, uint32_t arg4); /* 0x014e4c78 */
uint32_t record_crop_width_lookup(uint32_t key_a, uint32_t key_b); /* 0x014e7d8c */
uint32_t record_crop_height_lookup(uint32_t key_a, uint32_t key_b); /* 0x014e7e34 */
void recf_crop_area_fit(uint8_t *ctx, uint32_t *out); /* 0x014e8694 */
void af_ctx_set_pair_c_if_changed(uint8_t *record, const void *value); /* 0x014e9578 */
void af_ctx_set_quad_60_if_changed(uint8_t *record, const void *value); /* 0x014e95c0 */
void af_ctx_set_mode1_value_7c(uint8_t *record, uint16_t value); /* 0x014e9608 */
int32_t select_table_value_variant0(uint32_t selector, int32_t first_key, int32_t second_key); /* 0x014e9f20 */
uint32_t configuration_expand_flag_bits(uint32_t input); /* 0x014ebcf8 */
void af_ctx_set_u16x3_80_if_changed(uint8_t *record, uint16_t value, const uint16_t *in); /* 0x014ec730 */
uint32_t trace_channel_enabled(uint32_t channel); /* 0x014eeb90 */
uint32_t special_mode_flag_read(void); /* 0x014eebe4 */
uint8_t special_mode_config_byte(void); /* 0x014eec20 */
int32_t loadtest_initialize(void); /* 0x014eeec4 */
void activity_log_path_from_entry(uint32_t index, uint8_t *path_out); /* 0x014f09e4 */
void md5_transform_blocks(uint32_t *state, const uint8_t *data, size_t block_count); /* 0x014f1610 */
void md5_digest(const uint8_t *data, size_t length, uint8_t *digest); /* 0x014f24fc */
uint64_t volume_space_after_overhead(uint32_t volume, uint64_t space, uint64_t length, uint8_t mode); /* 0x014f2e24 */
uint32_t volume_request_evaluate(uint32_t volume, const struct VolumeRequest *request, uint64_t size, uint32_t flag); /* 0x014f31b4 */
uint32_t volume_remaining_files_after_reserve(uint32_t volume, uint16_t reserve); /* 0x014f3460 */
int32_t boot_information_append_event(const struct boot_information_pair *request); /* 0x014f5364 */
int32_t device_state_get(uint32_t *state); /* 0x014f5570 */
int get_system_mode_value(void); /* 0x014f5654 */
void machine_event_post_1792(void); /* 0x014f56b8 */
int32_t imgdc_init_default_config(void); /* 0x014f58ac */
void initialization_report_error(void); /* 0x014f58fc */
void initialization_report_system_halt(void); /* 0x014f5a28 */
int32_t imgdc_init_from_mode(void); /* 0x014f5a70 */
uint32_t event_table_machine_step(uint32_t machine); /* 0x014f6bc8 */
int32_t create_initcont_task(void); /* 0x014f7fdc */
uint32_t bt_error_code_map(int32_t code); /* 0x014fa40c */
uint32_t bt_request_kind_dispatch(uint32_t kind, uint32_t code, void *first, const uint64_t *second); /* 0x014fe430 */
_Bool bt_init_mode0(void); /* 0x015048f8 */
uint32_t bt_connection_disconnect(uint16_t handle, uint8_t reason, void *callback); /* 0x015062b0 */
int32_t post_command_1405_from_second_word(uint64_t ignored, uint32_t value); /* 0x01506a70 */
struct bt_connection *bt_connection_find_by_address(uint64_t address); /* 0x01509058 */
struct bt_connection *bt_connection_allocate(uint64_t address); /* 0x01509510 */
struct bt_entry *bt_entry_find_by_id(uint16_t id); /* 0x0150a128 */
struct bt_entry *bt_entry_append(void); /* 0x0150a384 */
struct bt_entry *bt_entry_find_by_name(const char *name); /* 0x0150a424 */
uint32_t bt_entry_request(uint8_t kind, struct bt_entry *entry, uint64_t address, void *callback, void *context); /* 0x0150a4a0 */
void bt_entry_set_name(const char *name, uint16_t code, uint32_t value, uint8_t flags); /* 0x0150aa90 */
uint32_t msg_pool_block_index(const void *block); /* 0x0150c03c */
void soft_timer_mark_fired(uint8_t number); /* 0x0150c19c */
uint32_t msg_pool_init(uint32_t flags); /* 0x0150c2bc */
void *msg_pool_alloc(uint32_t size); /* 0x0150c314 */
void msg_pool_free(void *block); /* 0x0150c42c */
uint32_t deferred_call_queue_init(uint32_t flags); /* 0x0150c4f4 */
uint32_t deferred_call_schedule(uint32_t delay, void (*callback)(void *context), void *context); /* 0x0150c5d4 */
uint32_t bt_packet_release_accounted(struct bt_buffer_pool *pool, struct bt_packet *packet); /* 0x0150c9a8 */
uint32_t bt_packet_allocate(uint16_t size, uint32_t flags, struct bt_packet **out); /* 0x0150ca28 */
uint32_t bt_packet_release(struct bt_packet *packet); /* 0x0150cc6c */
void hci_vendor_command_fc7e_send(uint8_t parameter); /* 0x0150de2c */
void bt_controller_start_step(void); /* 0x0150e068 */
void hci_vendor_command_fc24_send(uint32_t unused, uint8_t parameter); /* 0x0150e354 */
uint32_t bt_packet_enqueue(struct bt_packet *packet); /* 0x0150e8cc */
void bt_command_flow_set(uint8_t value); /* 0x0150e9dc */
uint32_t hci_create_connection_cancel(uint64_t address); /* 0x0150fd74 */
uint32_t hci_sniff_mode(uint16_t handle, uint16_t max_interval, uint16_t min_interval, uint16_t attempt, uint16_t timeout); /* 0x0151032c */
uint32_t hci_le_transmitter_test(uint8_t channel, uint8_t length, uint8_t payload); /* 0x01511948 */
void bt_pending_slots_release(void); /* 0x01511a68 */
uint32_t bt_tx_stream_read(uint8_t *param_1, uint32_t param_2, uint32_t *param_3); /* 0x01511dd8 */
struct bt_packet *bt_packet_create(uint32_t capacity); /* 0x0151210c */
uint32_t bt_packet_allocate_for_handle(uint16_t number, uint16_t length, uint32_t flags, struct bt_packet **out); /* 0x01512ff4 */
void bt_list_free_all_locked(void); /* 0x015142d8 */
void bt_link_request_send(struct bt_link_record *record); /* 0x01515174 */
uint32_t bt_l2cap_connect(uint64_t address, uint32_t psm, uint16_t *cid_out, uint8_t mode); /* 0x015153b8 */
void bt_l2cap_disconnect(uint32_t cid); /* 0x015156dc */
void bt_link_record_set_handle(uint64_t param_1, uint16_t param_2); /* 0x01516470 */
void bt_l2cap_init(void); /* 0x0151a554 */
void bt_l2cap_shutdown(void); /* 0x0151a5dc */
uint32_t bt_att_parse_range_request(void *unused_bearer, const uint8_t *pdu, uint32_t length, uint32_t unused_opcode, uint16_t *first_handle, uint16_t *last_handle, struct BtUuid *type); /* 0x0151b4f0 */
void bt_uuid_set(uint16_t *uuid, uint32_t short_uuid, const void *long_uuid); /* 0x0151b5ac */
void bt_att_state_init(uint8_t enable); /* 0x0151b838 */
void bt_gatt_init(void); /* 0x01520e50 */
uint32_t bt_att_bearer_peer_get(struct BtAttBearer *bearer, uint8_t *address, uint8_t *address_type); /* 0x0152202c */
_Bool u256_is_zero(const uint64_t value[4]); /* 0x01523220 */
uint64_t u256_add(uint64_t result[4], const uint64_t a[4], const uint64_t b[4]); /* 0x01523320 */
uint64_t u256_sub(uint64_t result[4], const uint64_t a[4], const uint64_t b[4]); /* 0x01523364 */
void bt_smp_send(uint8_t *context, uint8_t code, const uint8_t *payload, uint8_t length); /* 0x015235fc */
void u256_p256_reduce_wide(uint64_t *result, const uint64_t *wide); /* 0x01523740 */
struct BtBondEntry *bt_bond_find(uint64_t address, uint32_t type); /* 0x01526278 */
struct BtBondEntry *bt_bond_find_or_add(uint64_t address, uint32_t type); /* 0x015263c0 */
uint32_t bt_smp_start_security(uint64_t address, uint8_t type, uint8_t verify_level, uint8_t required_level); /* 0x01526e24 */
void processing_config_bytes_read(uint8_t *out, const uint32_t *keys, uint32_t count); /* 0x015298f0 */
void processing_config_halfwords_read(uint16_t *out, const uint32_t *keys, uint32_t count); /* 0x01529990 */
void configuration_copy_selected_words(uint8_t *destination, const uint8_t *source, const struct ConfigurationWordCopy *offsets, uint32_t count); /* 0x01529c1c */
void processing_byte_by_kind(const uint8_t *inputs, uint8_t *out); /* 0x01529e14 */
void processing_film_look_index(const uint8_t *inputs, uint8_t *look); /* 0x01529e70 */
void processing_input_table_byte_read(const uint8_t *input, uint8_t *out); /* 0x0152a32c */
uint32_t processing_threshold_index(uint32_t row, int32_t value); /* 0x0152a43c */
uint8_t processing_config_threshold_bucket(uint32_t value); /* 0x0152a514 */
uint8_t processing_bucket_config_byte_cached(uint8_t a, uint16_t b, uint16_t c, uint16_t d); /* 0x0152a570 */
uint8_t processing_threshold_config_byte_cached(uint8_t value); /* 0x0152a5e8 */
void processing_config_bytes_read_row_11(uint32_t index, uint32_t selector, uint8_t *out); /* 0x0152a660 */
void processing_halfwords_interpolate(uint16_t *out, int32_t lo, int32_t hi, const uint16_t *first, const uint16_t *second, int32_t position, uint8_t count); /* 0x0152a8fc */
uint8_t exposure_code_to_index(uint32_t value); /* 0x0152b698 */
int32_t exposure_stage_gate(void); /* 0x0152c1d0 */
void exposure_stage_a(void); /* 0x0152c2b0 */
uint16_t exposure_value_lookup_kind1(uint32_t a, uint32_t b); /* 0x0152c2fc */
void exposure_stage_d_kind1(void); /* 0x0152c3b0 */
void exposure_stage_b_kind2(void); /* 0x0152c444 */
void exposure_stage_c_kind2(void); /* 0x0152d3d0 */
void af_context_summary_store(const uint8_t bytes[7]); /* 0x0152e040 */
int32_t frame_selector_flag_read(void); /* 0x0152e454 */
void exposure_tracker_words_get(uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d); /* 0x0152e460 */
void exposure_stage_e_kind1(void); /* 0x0152e57c */
void exposure_tracker_update(uint32_t a, uint32_t b, int16_t c, int32_t context, int32_t nonzero, int32_t mode); /* 0x0152e6c4 */
uint32_t cache_clean_status(void *address, uint32_t length); /* 0x0152efd8 */
void cache_clean_range(void *address, uint32_t size); /* 0x0152eff8 */
uint8_t file_current_volume(void); /* 0x0152f020 */
void af_exposure_scale_factors(uint16_t factors[8]); /* 0x0152fe58 */
void data_synchronization_barrier(void); /* 0x0153162c */
void configuration_clear_workspace(void); /* 0x01531640 */
void imgdc_callback_list_clear(uint32_t kind); /* 0x0153169c */
uint32_t imgdc_backend_set_enabled(uint32_t kind, uint32_t enable); /* 0x01531824 */
uint32_t imgdc_callback_handle_allocate(struct ImgdcCallbackList *list); /* 0x015318cc */
void imgdc_callbacks_reset(void); /* 0x0153197c */
uint32_t timer_open(uint32_t id, void (*callback)(void)); /* 0x015319cc */
uint32_t timer_close(uint32_t id); /* 0x01531a70 */
int32_t imgdc_callback_register(uint32_t kind, void (*handler)(void), uint32_t priority, uint32_t *handle_out); /* 0x01531ad8 */
uint32_t imgdc_callback_unregister(uint32_t kind, uint32_t handle); /* 0x01531de4 */
void imgdc_backend_flag_set(uint32_t kind); /* 0x01532094 */
uint64_t hw_time_counter_read(void); /* 0x01532130 */
void hw_channel_write(uint32_t channel, uint32_t value); /* 0x0153213c */
_Bool platform_signal_is_set(uint32_t id); /* 0x015321d8 */
void hw_channel_set_mode(uint32_t channel, uint32_t mode); /* 0x01532880 */
uint32_t adc_channel_read(uint32_t channel, uint16_t *out); /* 0x01532a6c */
uint64_t adc_channel0_read_word(uint32_t *param_1); /* 0x01532adc */
uint32_t hw_event_signal(uint32_t kind, uint32_t value, uint64_t extra); /* 0x01533014 */
void lensdc_status_post(uint32_t unused, uint32_t first, uint32_t second); /* 0x01533090 */
void lensdc_position_post(int32_t position); /* 0x015330ec */
void af_lens_fit_prepare(uint32_t count, const float *knots, const float *values, float *constant, float *linear, float *quadratic, float *cubic); /* 0x01533330 */
float af_lens_fit_value(uint32_t count, const float *knots, const float *constant, const float *linear, const float *quadratic, const float *cubic, float position); /* 0x0153334c */
float float_sqrt(float value); /* 0x01533360 */
uint32_t special_mode_flag(void); /* 0x01533374 */
uint32_t special_mode_code(void); /* 0x01533388 */
uint32_t config_read_byte_wrapper(uint32_t key); /* 0x015333b0 */
void config_write_byte_checked(uint32_t key, uint32_t value); /* 0x015333c4 */
void rtos_log_message(const char *text, uint32_t words, const void *payload); /* 0x015333ec */
void rtos_lock_acquire(uint32_t param_1); /* 0x0153355c */
void rtos_lock_release(uint32_t param_1); /* 0x015335a8 */
void atomic_add_int32(int32_t *address, int32_t delta); /* 0x01533604 */
void wait_for_completion(uint64_t param_1, uint64_t param_2, uint64_t param_3, uint64_t param_4); /* 0x01533678 */
uint32_t rtos_event_wait(uint32_t event, void *reply, uint32_t timeout, uint32_t mode); /* 0x0153368c */
void peripheral_clear_bus_registry(void); /* 0x015336a0 */
void *memory_copy(void *destination, const void *source, size_t size); /* 0x01533ebc */
void memory_fill(uint64_t param_1, uint32_t param_2, uint32_t param_3); /* 0x01533ee0 */
const uint8_t *memory_compare(const void *a, const void *b, uint32_t size); /* 0x01534050 */
void string_append(char *destination, const char *source); /* 0x01534078 */
void generic_sort(void *base, uint32_t count, uint32_t element_bytes, void *keys, uint32_t key_bytes, int32_t (*compare)(const void *, const void *), void (*swap)(void *, void *, void *, void *)); /* 0x0153408c */
void hw_timer_cancel_pending(uint32_t id); /* 0x015340a0 */
uint32_t hw_timer_stop_entry(uint32_t id); /* 0x01534128 */
void hw_timer_arm_pending(uint32_t id, uint32_t mode, const void *request); /* 0x015341d0 */
void hw_timer_table_clear(void); /* 0x0153426c */
uint32_t hw_timer_handle_create(uint32_t id); /* 0x015342a0 */
uint32_t hw_timer_release(uint32_t id); /* 0x0153436c */
uint32_t timer_start_by_id(uint32_t timer_id, uint32_t mode, uint32_t period, uint32_t unit_index, void (*callback)(void)); /* 0x01534514 */
uint32_t hw_timer_stop(uint32_t timer); /* 0x01534640 */
uint32_t hw_timer_pulse_configure(uint32_t id, uint32_t period, uint32_t pulse_width, uint32_t clock_index, uint32_t invert); /* 0x015346a0 */
uint32_t hw_timer_period_from_source(uint32_t unused, uint32_t source, uint32_t divisor_index); /* 0x01534b34 */
uint32_t timer_create(uint32_t period, uintptr_t callback, volatile uint32_t *handle); /* 0x01534dc4 */
uint32_t timer_create_oneshot(uint32_t period, void (*callback)(void), uint32_t *handle); /* 0x01534e1c */
uint32_t timer_delete(uint32_t handle); /* 0x01534e74 */
uint32_t read_clock_value(void); /* 0x01534ed8 */
uint32_t sat_sub(uint32_t a, uint32_t b); /* 0x01534f50 */
_Bool unsigned_less_than(uint32_t a, uint32_t b); /* 0x01534f60 */
void hw_timer_interrupt_set_masked(uint32_t id, uint32_t masked); /* 0x01534f80 */
uint32_t timer_start_discard_handle(void *block); /* 0x01534fc4 */
uint32_t timer_start(void *block, uint32_t *handle_out); /* 0x01534ff8 */
uint32_t timer_stop(uint32_t handle); /* 0x01535028 */
void sensor_delay_chunked(uint32_t delay); /* 0x01535090 */
void af_tick_get(uint32_t *tick); /* 0x01535164 */
uint32_t tick_time_since(uint32_t base); /* 0x01535178 */
uint32_t read_debug_time(void); /* 0x0153518c */
_Bool lens_is_zoom_capable(void); /* 0x01535520 */
uint32_t af_session_option_class(void); /* 0x01535558 */
_Bool af_lens_option_72144e_active(void); /* 0x015356dc */
_Bool af_lens_distance_adjust_enabled(void); /* 0x0153576c */
_Bool lens_drive_ready(void); /* 0x01535830 */
void af_area_geometry_row(uint32_t kind, uint32_t variant, const uint16_t *aspect, uint32_t row[6]); /* 0x01535948 */
void sensor_aspect_get(uint16_t out[2]); /* 0x01535a98 */
_Bool af_aspect_is_stock(const uint16_t *aspect); /* 0x01535b48 */
void af_area_unit_geometry(uint32_t kind, uint32_t variant, const void *aspect_block, uint32_t out[6]); /* 0x01535bc0 */
uint32_t lens_reply_status_bool(uint32_t status); /* 0x01535c90 */
void lens_position_completion(uint64_t status, const uint16_t *position); /* 0x01535c9c */
void lens_reply_status_notify(uint32_t status); /* 0x01535ce0 */
void lens_focus_position_send(void (*callback)(uint32_t, int16_t), uint8_t option, uint8_t mode, uint8_t value); /* 0x0153678c */
uint8_t af_reported_latency_byte(void); /* 0x015375b0 */
void lens_state_save_and_notify(int32_t enable); /* 0x0153761c */
uint32_t af_lens_comm_state_not_2(void); /* 0x015377ac */
void lens_comm_status_read(struct LensCommStatus *out); /* 0x01537b34 */
uint32_t af_status_flag_byte_sign(void); /* 0x01537fbc */
_Bool platform_input_selector(void); /* 0x01537fe0 */
_Bool af_input_switch_active(void); /* 0x01538004 */
void lens_platform_value_get(uint16_t *out); /* 0x01538184 */
void lens_id_get(uint64_t *id); /* 0x015381f0 */
uint32_t lens_cfg_7200ae_is_1(void); /* 0x015382d8 */
uint32_t lens_cfg_720315_is_1(void); /* 0x01538300 */
uint32_t af_lens_table_state_query(void); /* 0x0153839c */
uint32_t af_lens_state_values_get(uint16_t *value, uint8_t *shift_a, uint8_t *shift_b); /* 0x015383c4 */
int32_t af_config_byte_scale_for_kind(int32_t kind, uint32_t value); /* 0x015386e0 */
void af_drive_profile_remap(uint32_t kind, uint32_t *mode, uint32_t *profile); /* 0x01538788 */
uint32_t af_drive_limit_column(uint32_t profile, uint32_t state); /* 0x015387c8 */
int32_t af_steps_for_distance(int32_t distance); /* 0x01538800 */
int8_t lens_row_table_byte(uint32_t row, uint32_t column, uint32_t index, const int16_t *breakpoints); /* 0x0153886c */
void lens_row_curve_expand(uint32_t row, uint32_t column, const int32_t *in, int32_t *out); /* 0x01538a6c */
int32_t lens_temperature_delta(uint32_t row, uint32_t index, uint32_t steps, uint32_t cold); /* 0x01538ba0 */
int32_t af_distance_for_steps(int32_t steps); /* 0x01538c58 */
uint32_t af_ramp_steps_within_time(int32_t steps, uint32_t dt); /* 0x01538cac */
uint32_t af_ramp_extra_us(int32_t steps, int32_t floor_steps); /* 0x01538dbc */
uint32_t af_lens_code_bank(uint32_t key); /* 0x01538f00 */
uint32_t af_lens_code_from_input(uint32_t input); /* 0x01538f38 */
uint32_t af_lens_input_from_code(uint32_t code); /* 0x01538f70 */
uint32_t lens_code_validate(uint32_t code, uint32_t flag); /* 0x01538fc0 */
uint32_t af_lens_area_word_fill(uint32_t entry, uint32_t *out_input, uint16_t *out_half); /* 0x01538ff8 */
uint32_t af_pack_halfword_pair(int32_t high, uint32_t low); /* 0x0153907c */
uint16_t lens_f_number_x100(uint32_t code, uint32_t row); /* 0x015390b0 */
int32_t lens_aperture_value_x100(uint32_t code, uint32_t row); /* 0x01539170 */
int16_t af_lens_table_value(uint32_t code, uint32_t row); /* 0x015391cc */
uint16_t af_lens_f_number_x100(uint32_t code, uint32_t row); /* 0x01539208 */
int32_t af_lens_table_value_tenths(uint32_t code, uint32_t row); /* 0x01539248 */
int16_t af_lens_table_value_tenths_row0(uint32_t code); /* 0x01539260 */
int8_t af_lens_code_trim(uint32_t code); /* 0x01539278 */
int32_t af_curve_lookup_int8(int16_t value); /* 0x0153930c */
int32_t af_lens_range_correction(uint32_t code, uint32_t row, uint32_t aux); /* 0x015393fc */
int32_t af_active_range(uint32_t code, uint32_t row, uint32_t aux); /* 0x01539564 */
int32_t af_lens_row_offset(uint32_t row); /* 0x015395b0 */
uint32_t af_lens_first_code_at_f_number(uint32_t row, uint16_t f_number_x100); /* 0x015395ec */
uint32_t af_lens_aux_lookup(uint32_t a, uint32_t b); /* 0x01539660 */
uint32_t lens_row_code_bound_for_code_upper(uint32_t row, uint16_t limit); /* 0x0153969c */
uint32_t lens_row_code_upper_bound(uint64_t row, int16_t code); /* 0x01539710 */
uint32_t lens_row_code_bound_for_code_lower(uint32_t row, uint16_t f_number_x100); /* 0x0153974c */
uint32_t lens_row_code_lower_bound(int32_t row, int16_t code); /* 0x015397fc */
uint32_t af_lens_last_code_within_f_number(uint32_t row, uint16_t f_number_x100); /* 0x01539874 */
uint32_t af_lens_last_code_within_range(uint32_t row, int16_t limit, uint32_t mode); /* 0x015398e4 */
uint32_t af_lens_row_code_search(uint32_t row, uint16_t limit); /* 0x01539964 */
uint32_t af_lens_row_code_upper_cfg(uint32_t row, uint16_t limit); /* 0x01539a14 */
uint32_t af_lens_pair_select_nearest(uint32_t first, uint32_t second, uint32_t value); /* 0x01539cb8 */
int16_t af_scale_to_stops_x100(uint32_t x); /* 0x01539dd8 */
uint32_t af_lens_row_config_24bit(int32_t row); /* 0x01539f04 */
int32_t af_lens_row_value_x10_722134(int32_t row); /* 0x01539f50 */
int32_t af_lens_row_value_x10_7221fd(int32_t row); /* 0x01539fa4 */
uint32_t lens_key_matches_state(uint32_t key, uint32_t state); /* 0x0153a0e8 */
uint16_t lens_row_config_halfword(uint32_t row); /* 0x0153a1bc */
int32_t lens_calibration_base_offset(uint32_t row, uint32_t variant); /* 0x0153a1e0 */
uint32_t lens_row_table_value(int32_t row, int16_t position); /* 0x0153a30c */
int16_t af_lens_curve_point(uint32_t row, uint32_t kind, uint32_t key); /* 0x0153a48c */
uint32_t lens_row_level_pair(uint32_t selector, uint32_t profile_arg, uint32_t row, uint32_t kind, uint32_t state, int16_t *out_first, int16_t *out_second); /* 0x0153a600 */
int16_t lens_temperature_compensate(uint32_t row, uint32_t kind, uint32_t temperature, int32_t value_in); /* 0x0153a6a8 */
void af_lens_temperature_delta(uint32_t row, uint32_t kind, int16_t position, int16_t *out, uint32_t steps, uint32_t mode); /* 0x0153aa30 */
int32_t lens_row_level(uint32_t row, uint32_t kind); /* 0x0153ac94 */
uint32_t lens_row_table_value_default(uint32_t row); /* 0x0153ae0c */
int16_t lens_offset_adjust(int16_t value, uint32_t direction, uint32_t lens_mode); /* 0x0153ae3c */
int32_t af_value_times_150(int32_t value); /* 0x0153aef0 */
uint32_t af_drive_speed_threshold_7215a6(void); /* 0x0153aefc */
uint32_t af_drive_min_speed_threshold(void); /* 0x0153af34 */
int16_t lens_convert_target(uint32_t frame_aux, uint32_t aux_56, int32_t value); /* 0x0153afa4 */
uint32_t af_drive_table_row(uint32_t profile); /* 0x0153b150 */
uint32_t seed_clock_value(uint32_t variant, uint32_t mode, uint32_t profile, uint32_t kind); /* 0x0153b218 */
uint32_t af_drive_table_accel_b(uint32_t variant, uint32_t mode, uint32_t profile, uint32_t kind); /* 0x0153b330 */
uint32_t af_drive_table_limit(uint32_t variant, uint32_t mode, uint32_t profile, uint32_t kind); /* 0x0153b420 */
uint32_t af_drive_overhead(uint32_t variant, uint32_t mode, uint32_t profile, uint32_t kind); /* 0x0153b4ac */
uint32_t af_drive_table_overhead(uint32_t variant, uint32_t mode, uint32_t profile, uint32_t kind); /* 0x0153b53c */
uint32_t af_drive_table_accel_a(uint32_t variant, uint32_t mode, uint32_t profile, uint32_t kind); /* 0x0153b5cc */
uint32_t af_drive_table_speed(uint32_t variant, uint32_t mode, uint32_t profile, uint32_t kind); /* 0x0153b638 */
uint32_t lens_position_tolerance(uint32_t variant, uint32_t mode, uint32_t profile, uint32_t kind); /* 0x0153b6d4 */
uint16_t af_lens_row_step_scale(int32_t row); /* 0x0153b7c8 */
uint32_t af_lens_code_step_scale(uint32_t code, uint32_t row); /* 0x0153b854 */
uint32_t af_step_distance(uint32_t row, uint32_t code, uint32_t value); /* 0x0153b8b4 */
uint16_t af_step_scale(uint32_t row, uint32_t code, uint32_t percent); /* 0x0153b90c */
int32_t af_step_scale_wide(uint32_t row, uint32_t code, int32_t percent); /* 0x0153bb38 */
void af_lens_table_block_fill(uint8_t *block, uint32_t row); /* 0x0153bb6c */
int16_t lens_code_correct(int16_t target, uint32_t row, uint32_t code_from, uint32_t code_to, uint32_t unused_a, uint32_t unused_b, uint32_t lens_mode); /* 0x0153c730 */
void lens_calibration_offset(uint32_t row, uint32_t lens_code, uint32_t temperature_c, uint32_t kind, int16_t *offset_lower, int16_t *offset_upper); /* 0x0153c90c */
uint16_t af_lens_target_passthrough(int16_t target, uint32_t word, uint32_t zero); /* 0x0153cb10 */
_Bool lens_row_in_range(int32_t index); /* 0x0153cb14 */
_Bool af_frame_id_split(uint32_t frame_id, int32_t *index_out, uint16_t *fraction_out); /* 0x0153cc0c */
_Bool af_frame_id_usable(uint32_t frame_id); /* 0x0153cfd0 */
uint32_t af_frame_id_pack(int32_t index, uint16_t fraction); /* 0x0153cfec */
int32_t af_lens_row_upper_level(uint32_t row, uint32_t flag); /* 0x0153d594 */
int16_t af_row_bucket_for_value(int16_t value); /* 0x0153d5e0 */
int16_t af_row_bucket_for_code(uint32_t input); /* 0x0153d658 */
int32_t af_lens_aperture_value(int16_t level, uint32_t row, uint32_t code, uint32_t drive_arg, uint64_t zero, uint32_t one); /* 0x0153d6d4 */
void af_lens_default_table(uint32_t row, uint8_t table[176]); /* 0x0153d75c */
uint16_t af_f_number_x100_to_boundary(uint32_t f_number_x100); /* 0x0153d86c */
uint16_t af_boundary_spread_to_f_number_x100(uint32_t spread); /* 0x0153d8d4 */
uint16_t af_millistops_to_f_number_x100(int32_t millistops); /* 0x0153d994 */
void af_lens_boundary_table_near(uint32_t row, uint32_t code, uint8_t table[176]); /* 0x0153d9d0 */
void af_lens_boundary_table_far(uint32_t row, uint32_t code, uint8_t table[176]); /* 0x0153dcac */
int32_t af_f_number_x100_to_millistops(uint16_t f_number_x100); /* 0x0153dd30 */
uint32_t af_drive_overhead_disabled(void); /* 0x0153dd90 */
int af_platform_input_state(void); /* 0x0153dda8 */
int16_t af_lens_mode_offset(uint32_t lens_mode_flag); /* 0x0153ddbc */
_Bool af_lens_calibration_active(void); /* 0x0153dde8 */
void af_lens_table_mode_apply(int32_t mode); /* 0x0153de20 */
_Bool lens_calibration_enabled(void); /* 0x0153e0c0 */
uint16_t lens_position_to_distance_code(int16_t position, int32_t row_index, uint32_t lens_code, uint32_t temperature_c, uint32_t flag_a, uint32_t flag_b); /* 0x0153e0e4 */
int16_t lens_distance_code_to_position(uint32_t code, int32_t row_index, uint32_t lens_code, uint32_t temperature_c, uint32_t flag_a, uint32_t flag_b); /* 0x0153e754 */
int32_t af_frame_id_scale_value(uint32_t frame_id, int16_t position); /* 0x0153eb98 */
int16_t lens_distance_code_to_position_interpolated(uint16_t code, int32_t row_index, uint16_t row_fraction, uint32_t lens_code, uint32_t temperature_c, uint32_t flag_a, uint32_t flag_b); /* 0x0153ed10 */
_Bool af_lens_offset_configured(void); /* 0x0153ee40 */
void af_extrapolate_frame_data(uint32_t word_older2, uint32_t word_older1, uint32_t word_newest, uint64_t time, uint32_t frame_older2, uint32_t frame_older1, uint32_t frame_newest, int32_t *index_out, uint32_t *frame_out); /* 0x0153ee80 */
uint32_t af_lens_zone(void); /* 0x0153f024 */
void af_drive_ramp(uint32_t limit, uint32_t v0, uint32_t accel, uint16_t *ramp_steps, uint32_t *speed, uint32_t *ramp_us); /* 0x0153f13c */
uint64_t af_drive_ramp_distance(uint64_t rate, uint64_t dt_us); /* 0x0153f254 */
int16_t af_drive_position_at_time_us(int32_t time_us, const struct AfFocusMoveProfile *p); /* 0x0153f2f8 */
int32_t af_drive_time_us(uint16_t target, const struct AfFocusMoveProfile *p); /* 0x0153f530 */
void af_drive_limits_finish(const uint8_t *profile, uint32_t row, uint32_t state, uint32_t temp, uint32_t kind, int16_t *low, int16_t *high); /* 0x0153f838 */
uint64_t af_drive_limits_compute(uint32_t selector, uint32_t profile_arg, uint32_t row, uint32_t kind, uint32_t state, int16_t *out_low, int16_t *out_high, uint32_t temp, uint32_t unused_sp00, uint32_t use_curve, uint32_t unused_sp10, uint32_t state_sp18, const void *profile); /* 0x0153f958 */
uint64_t af_drive_limits_by_kind(uint32_t a, uint32_t b, uint32_t kind, uint32_t d, uint32_t enabled, uint32_t f, int16_t *out_g, int16_t *out_h, uint32_t s0, uint64_t s8, uint32_t s10, uint32_t s18, uint32_t s20, uint64_t s28); /* 0x0153fea8 */
void af_lens_range_query(uint32_t selector, uint32_t profile_arg, uint32_t row, uint32_t kind, int16_t *out_low, int16_t *out_high, uint32_t temp, uint32_t unused_w7, uint64_t unused_sp00, uint32_t state, const void *profile); /* 0x0153ff44 */
void af_lens_range_query_by_frame_kind(uint32_t row, uint32_t kind, uint32_t frame_kind, uint32_t profile_arg, uint32_t enabled, int16_t *out_low, int16_t *out_high, uint32_t unused_w7, uint64_t unused_sp00, uint32_t temp, uint32_t state, const void *profile); /* 0x015401d4 */
int16_t lens_position_convert_core(int32_t split_a, int32_t id_a, int32_t split_b, int32_t id_b, int16_t position, uint64_t unused_x5, uint64_t unused_x6, int16_t mark_a_in, int16_t mark_b_in, uint64_t unused_08, uint64_t unused_10, uint32_t arg_18, uint32_t arg_20, uint32_t scale_flag, uint32_t arg_30, uint32_t temperature, struct LensConvertContext *context, struct LensConvertCache *cache, struct LensConvertTables *tables); /* 0x0154025c */
uint32_t af_lens_step_by_threshold(uint32_t row, int16_t threshold, int16_t base, int16_t limit); /* 0x01540fb8 */
uint32_t af_lens_position_knot_find(uint32_t code); /* 0x015410fc */
uint32_t af_directaf_precondition(void); /* 0x015411ac */
void af_drive_distance_adjust(int flag, uint16_t distance, uint16_t *adjusted, uint16_t *aux, int32_t *extra_us); /* 0x015411b8 */
void af_drive_profile_build(const struct AfDriveMotionRequest *request, struct AfDriveMotionPlan *plan); /* 0x01541270 */
void af_lens_table_state_derive(void); /* 0x0154165c */
void af_lens_table_state_reset(void); /* 0x0154171c */
void af_lens_table_initialize(int32_t); /* 0x0154176c */
uint8_t af_exposure_limit_reached(int16_t limit); /* 0x015426fc */
void af_exposure_triple_from_config_alt(uint32_t kind, int16_t limit, uint16_t *out); /* 0x01542734 */
void af_exposure_triple_lookup(uint16_t *value, int16_t limit, uint16_t out[3], const uint8_t *record); /* 0x01542b00 */
void af_exposure_triple_from_config(uint32_t kind, int16_t limit, uint16_t *out); /* 0x01542e58 */
uint32_t af_context_base_flags_all_set(uint32_t handle, uint64_t mask); /* 0x0154362c */
void af_context_store_base_section(uint32_t handle, const void *source); /* 0x01543684 */
void af_context_store_query_section(uint32_t handle, const void *source); /* 0x015436d8 */
void af_context_store_session_section(uint32_t handle, const void *source); /* 0x01543734 */
void af_context_store_section_758(uint32_t handle, const void *source); /* 0x01543790 */
void af_ctx_request_block_set(uint32_t handle, const void *source); /* 0x01543848 */
void af_ctx_area_block_set(uint32_t handle, const void *source, uint32_t index); /* 0x01543900 */
void af_context_store_qword_758(uint32_t handle, uint64_t value); /* 0x01543a1c */
uint32_t af_ctx_lens_check(uint32_t context); /* 0x01543c94 */
void af_ctx_set_lens_check(uint32_t handle, uint32_t value); /* 0x01543ce4 */
uint32_t af_ctx_mode_a(uint32_t context); /* 0x01543d38 */
uint32_t scene_recognition_id(void); /* 0x01543d88 */
void af_ctx_set_mode_a(uint32_t handle, uint32_t value); /* 0x01543dc4 */
uint16_t af_ctx_mode_b(uint32_t context); /* 0x01543e18 */
void af_ctx_set_mode_b(uint32_t handle, uint16_t value); /* 0x01543e68 */
uint16_t scene_recognition_flags(void); /* 0x01543ebc */
uint32_t sensor_mode(uint32_t context); /* 0x01543ef8 */
void af_ctx_set_sensor_mode(uint32_t handle, uint32_t value); /* 0x01543f48 */
uint32_t af_ctx_byte_d4(uint32_t context); /* 0x01543f9c */
void af_ctx_set_byte_d4(uint32_t handle, uint8_t value); /* 0x01543fec */
uint16_t af_ctx_half_ae(uint32_t context); /* 0x01544040 */
void af_ctx_set_half_ae(uint32_t handle, uint16_t value); /* 0x01544090 */
uint16_t af_ctx_half_8c(uint32_t context); /* 0x015440e4 */
void af_ctx_set_half_8c(uint32_t handle, int16_t value); /* 0x01544134 */
uint32_t af_ctx_word_204(uint32_t context); /* 0x01544188 */
void af_ctx_set_word_204(uint32_t handle, uint32_t value); /* 0x015441d8 */
uint32_t af_ctx_word_208(uint32_t context); /* 0x0154422c */
void af_ctx_set_word_208(uint32_t handle, uint32_t value); /* 0x0154427c */
uint32_t af_ctx_word_d8(uint32_t context); /* 0x015442d0 */
void af_ctx_set_word_d8(uint32_t handle, uint32_t value); /* 0x01544320 */
uint32_t af_ctx_frame_format(uint32_t context); /* 0x01544374 */
void af_ctx_set_frame_format(uint32_t handle, const uint32_t *value); /* 0x015443c4 */
uint32_t af_ctx_word_dc(uint32_t context); /* 0x01544418 */
void af_ctx_set_word_dc(uint32_t handle, uint32_t value); /* 0x01544468 */
uint32_t af_ctx_word_e0(uint32_t context); /* 0x015444bc */
void af_ctx_set_word_e0(uint32_t handle, uint32_t value); /* 0x0154450c */
uint32_t af_ctx_word_e4(uint32_t context); /* 0x01544560 */
void af_ctx_set_word_e4(uint32_t handle, uint32_t value); /* 0x015445b0 */
uint32_t af_ctx_word_e8(uint32_t context); /* 0x01544604 */
void af_ctx_set_word_e8(uint32_t handle, uint32_t value); /* 0x01544654 */
uint32_t af_ctx_word_ec(uint32_t context); /* 0x015446a8 */
void af_ctx_set_word_ec(uint32_t handle, uint32_t value); /* 0x015446f8 */
uint32_t af_ctx_word_f0(uint32_t context); /* 0x0154474c */
void af_ctx_set_word_f0(uint32_t handle, uint32_t value); /* 0x0154479c */
uint32_t af_ctx_word_f4(uint32_t context); /* 0x015447f0 */
void af_ctx_set_word_f4(uint32_t handle, uint32_t value); /* 0x01544840 */
uint32_t af_ctx_word_f8(uint32_t handle); /* 0x01544894 */
void af_ctx_set_word_f8(uint32_t handle, uint32_t value); /* 0x015448e4 */
uint32_t af_ctx_word_fc(uint32_t context); /* 0x01544938 */
void af_ctx_set_word_fc(uint32_t handle, uint32_t value); /* 0x01544988 */
uint32_t af_ctx_word_274(uint32_t context); /* 0x015449dc */
void af_ctx_set_word_274(uint32_t handle, uint32_t value); /* 0x01544a2c */
uint32_t af_ctx_selected_cell_value(uint32_t context); /* 0x01544a80 */
uint32_t af_ctx_word_100(uint32_t context); /* 0x01544ad0 */
void af_ctx_set_word_100(uint32_t handle, uint32_t value); /* 0x01544b20 */
void af_ctx_set_selected_cell_value(uint32_t handle, uint32_t value); /* 0x01544b74 */
int32_t af_ctx_selected_cell_is_state_5(uint32_t context); /* 0x01544bc8 */
void af_ctx_set_selected_cell_state_5_if_1(uint32_t handle, uint32_t flag); /* 0x01544c18 */
uint32_t af_ctx_any_cell_state_1_or_2(uint32_t handle); /* 0x01544c6c */
void af_ctx_set_selected_cell_state_1(uint32_t handle, uint32_t unused); /* 0x01544cbc */
uint32_t af_ctx_word_108(uint32_t handle); /* 0x01544d10 */
void af_ctx_set_word_108(uint32_t handle, uint32_t value); /* 0x01544d60 */
uint16_t af_ctx_selected_cell_half_8(uint32_t context); /* 0x01544db4 */
void af_ctx_set_selected_cell_half_8(uint32_t handle, int16_t value); /* 0x01544e04 */
uint32_t af_ctx_word_20c(uint32_t context); /* 0x01544e58 */
void af_ctx_set_word_20c(uint32_t handle, uint32_t value); /* 0x01544ea8 */
uint32_t af_ctx_word_120(uint32_t handle); /* 0x01544efc */
void af_ctx_set_word_120(uint32_t handle, uint32_t value); /* 0x01544f4c */
uint16_t af_ctx_half_8e(uint32_t context); /* 0x01544fa0 */
void af_ctx_set_half_8e(uint32_t handle, int16_t value); /* 0x01544ff0 */
uint32_t af_ctx_word_88(uint32_t context); /* 0x01545044 */
void af_ctx_set_word_88(uint32_t handle, uint32_t value); /* 0x01545094 */
uint16_t af_ctx_half_90(uint32_t context); /* 0x015450e8 */
void af_ctx_set_half_90(uint32_t handle, int16_t value); /* 0x01545138 */
uint16_t af_ctx_half_94(uint32_t context); /* 0x0154518c */
void af_ctx_set_half_94(uint32_t handle, int16_t value); /* 0x015451dc */
uint32_t frame_aperture_mode(uint32_t context); /* 0x01545230 */
void af_ctx_set_frame_aperture_mode(uint32_t handle, uint32_t value); /* 0x01545280 */
uint16_t af_ctx_half_92(uint32_t handle); /* 0x0154534c */
void af_ctx_set_half_92(uint32_t handle, int16_t value); /* 0x0154539c */
uint32_t af_ctx_word_124(uint32_t handle); /* 0x015453f0 */
void af_ctx_set_word_124(uint32_t handle, uint32_t value); /* 0x01545440 */
uint16_t af_ctx_half_96(uint32_t handle); /* 0x01545494 */
void af_ctx_set_half_96(uint32_t handle, int16_t value); /* 0x015454e4 */
uint16_t af_ctx_half_98(uint32_t context); /* 0x01545538 */
void af_ctx_set_half_98(uint32_t handle, int16_t value); /* 0x01545588 */
uint16_t af_ctx_half_9a(uint32_t handle); /* 0x015455dc */
void af_ctx_set_half_9a(uint32_t handle, int16_t value); /* 0x0154562c */
uint32_t af_ctx_always_zero(void); /* 0x01545680 */
void af_ctx_set_word_12c(uint32_t handle, uint32_t value); /* 0x01545688 */
uint32_t af_ctx_frame_kind(uint32_t context); /* 0x015456dc */
void af_ctx_set_frame_kind(uint32_t handle, uint32_t value); /* 0x0154572c */
uint64_t af_ctx_qword_0c(uint32_t handle); /* 0x01545780 */
uint16_t af_ctx_cell_count_bytes(uint32_t context); /* 0x015457d0 */
void af_ctx_set_qword_0c(uint32_t handle, const uint64_t *value); /* 0x015457f8 */
uint64_t af_ctx_frame_size_pair(uint32_t context); /* 0x0154584c */
void af_ctx_set_frame_size_pair(uint32_t handle, const uint64_t *value); /* 0x0154589c */
uint32_t af_ctx_word_210(uint32_t context); /* 0x015458f0 */
void af_ctx_set_word_210(uint32_t handle, uint32_t value); /* 0x01545940 */
uint32_t af_ctx_word_214(uint32_t context); /* 0x01545994 */
void af_ctx_set_word_214(uint32_t handle, uint32_t value); /* 0x015459e4 */
uint32_t af_ctx_word_134(uint32_t handle); /* 0x01545a38 */
void af_ctx_set_scale_percent(uint32_t handle, uint16_t value); /* 0x01545a88 */
uint16_t af_ctx_scale_percent(uint32_t context); /* 0x01545adc */
void af_ctx_set_word_134(uint32_t handle, uint32_t value); /* 0x01545b2c */
uint32_t af_ctx_word_138(uint32_t handle); /* 0x01545b80 */
void af_ctx_set_word_138(uint32_t handle, uint32_t value); /* 0x01545bd0 */
uint32_t af_ctx_word_13c(uint32_t handle); /* 0x01545c24 */
void af_ctx_set_word_13c(uint32_t handle, uint32_t value); /* 0x01545c74 */
uint64_t af_ctx_u16x3_1c(uint32_t context); /* 0x01545cc8 */
void af_ctx_set_u16x3_1c(uint32_t handle, const uint16_t value[3]); /* 0x01545d3c */
uint64_t af_ctx_qword_24(uint32_t context); /* 0x01545d90 */
void af_ctx_set_qword_24(uint32_t handle, const uint64_t *value); /* 0x01545de0 */
uint64_t af_ctx_qword_14(uint32_t context); /* 0x01545e34 */
void af_ctx_set_qword_14(uint32_t handle, const uint64_t *value); /* 0x01545e84 */
void af_ctx_set_half_b2(uint32_t handle, uint16_t value); /* 0x01545ed8 */
uint16_t af_ctx_half_b2(uint32_t context); /* 0x01545f2c */
uint16_t af_ctx_half_b4(uint32_t context); /* 0x01545f7c */
void af_ctx_set_half_b4(uint32_t handle, uint16_t value); /* 0x01545fcc */
uint32_t af_ctx_word_128(uint32_t handle); /* 0x01546020 */
void af_ctx_set_word_128(uint32_t handle, uint32_t value); /* 0x01546070 */
uint32_t af_ctx_word_140(uint32_t handle); /* 0x015460c4 */
void af_ctx_set_word_140(uint32_t handle, uint32_t value); /* 0x01546114 */
uint32_t af_ctx_word_144(uint32_t context); /* 0x01546168 */
void af_ctx_set_word_144(uint32_t handle, uint32_t value); /* 0x015461b8 */
uint32_t af_ctx_word_148(uint32_t context); /* 0x0154620c */
void af_ctx_set_word_148(uint32_t handle, uint32_t value); /* 0x0154625c */
uint32_t af_ctx_word_14c(uint32_t context); /* 0x015462b0 */
void af_ctx_set_word_14c(uint32_t handle, uint32_t value); /* 0x01546300 */
uint32_t af_ctx_word_21c(uint32_t context); /* 0x01546354 */
void af_ctx_set_word_21c(uint32_t handle, uint32_t value); /* 0x015463a4 */
uint32_t af_ctx_word_218(uint32_t context); /* 0x015463f8 */
void af_ctx_set_word_218(uint32_t handle, uint32_t value); /* 0x01546448 */
uint32_t af_ctx_word_234(uint32_t context); /* 0x0154649c */
void af_ctx_set_word_234(uint32_t handle, uint32_t value); /* 0x015464ec */
uint32_t af_ctx_word_224(uint32_t context); /* 0x01546540 */
void af_ctx_set_word_224(uint32_t handle, uint32_t value); /* 0x01546590 */
uint32_t af_ctx_unit_state(uint32_t context); /* 0x015465e4 */
void af_ctx_set_unit_state(uint32_t handle, uint32_t value); /* 0x01546634 */
uint32_t af_ctx_word_154(uint32_t context); /* 0x01546688 */
void af_ctx_set_word_154(uint32_t handle, uint32_t value); /* 0x015466d8 */
uint32_t af_ctx_word_15c(uint32_t context); /* 0x0154672c */
void af_ctx_set_word_15c(uint32_t handle, uint32_t value); /* 0x0154677c */
uint32_t af_ctx_word_158(uint32_t context); /* 0x015467d0 */
void af_ctx_set_word_158(uint32_t handle, uint32_t value); /* 0x01546820 */
uint32_t af_ctx_word_238(uint32_t context); /* 0x01546874 */
void af_ctx_set_word_238(uint32_t handle, uint32_t value); /* 0x015468c4 */
uint32_t af_ctx_word_160(uint32_t context); /* 0x01546918 */
void af_ctx_set_word_160(uint32_t handle, uint32_t value); /* 0x01546968 */
uint32_t af_ctx_word_220(uint32_t context); /* 0x015469bc */
void af_ctx_set_word_220(uint32_t handle, uint32_t value); /* 0x01546a0c */
uint32_t af_ctx_word_228(uint32_t context); /* 0x01546a60 */
void af_ctx_set_word_228(uint32_t handle, uint32_t value); /* 0x01546ab0 */
struct AfLensBlockCopy af_ctx_lens_block_copy(uint32_t handle); /* 0x01546b04 */
uint32_t af_ctx_word_22c(uint32_t context); /* 0x01546b78 */
void af_ctx_set_word_22c(uint32_t handle, uint32_t value); /* 0x01546bc8 */
uint32_t af_ctx_word_230(uint32_t handle); /* 0x01546c1c */
void af_ctx_set_word_230(uint32_t handle, uint32_t value); /* 0x01546c6c */
void af_ctx_set_half_b6(uint32_t handle, uint16_t value); /* 0x01546cc0 */
uint32_t af_ctx_word_23c(uint32_t context); /* 0x01546d14 */
uint32_t af_ctx_word_240(uint32_t context); /* 0x01546d64 */
void af_ctx_set_word_240(uint32_t handle, uint32_t value); /* 0x01546db4 */
void af_ctx_set_word_23c(uint32_t handle, uint32_t value); /* 0x01546e08 */
int16_t af_ctx_position_00(uint32_t handle); /* 0x01546e5c */
void af_ctx_position_00_set(uint32_t handle, int16_t value); /* 0x01546eb4 */
int16_t af_ctx_position_02(uint32_t context); /* 0x01546f10 */
void af_ctx_position_02_set(uint32_t handle, int16_t value); /* 0x01546f68 */
int16_t af_ctx_position_04(uint32_t context); /* 0x01546fc4 */
void af_ctx_position_04_set(uint32_t handle, int16_t value); /* 0x0154701c */
int16_t af_ctx_position_06(uint32_t handle); /* 0x01547078 */
void af_ctx_position_06_set(uint32_t handle, int16_t value); /* 0x015470d0 */
int16_t af_ctx_position_08(uint32_t handle); /* 0x0154712c */
void af_ctx_position_08_set(uint32_t handle, int16_t value); /* 0x01547184 */
int16_t af_ctx_position_0a(uint32_t handle); /* 0x015471e0 */
void af_ctx_position_0a_set(uint32_t handle, int16_t value); /* 0x01547238 */
int16_t af_ctx_position_0c(uint32_t handle); /* 0x01547294 */
void af_ctx_position_0c_set(uint32_t handle, int16_t value); /* 0x015472ec */
int16_t af_ctx_position_0e(uint32_t context); /* 0x01547348 */
void af_ctx_position_0e_set(uint32_t handle, int16_t value); /* 0x015473a0 */
int16_t af_ctx_position_10(uint32_t handle); /* 0x015473fc */
void af_ctx_position_10_set(uint32_t handle, int16_t value); /* 0x01547454 */
int16_t af_ctx_position_12(uint32_t handle); /* 0x015474b0 */
void af_ctx_position_12_set(uint32_t handle, int16_t value); /* 0x01547508 */
int16_t af_ctx_position_14(uint32_t handle); /* 0x01547564 */
void af_ctx_position_14_set(uint32_t handle, int16_t value); /* 0x015475bc */
int16_t af_ctx_position_16(uint32_t handle); /* 0x01547618 */
void af_ctx_position_16_set(uint32_t handle, int16_t value); /* 0x01547670 */
int16_t af_ctx_position_18(uint32_t handle); /* 0x015476cc */
void af_ctx_position_18_set(uint32_t handle, int16_t value); /* 0x01547724 */
int16_t af_ctx_position_1a(uint32_t context); /* 0x01547780 */
void af_ctx_position_1a_set(uint32_t handle, int16_t value); /* 0x015477d8 */
int16_t af_ctx_position_1c(uint32_t handle); /* 0x01547834 */
void af_ctx_position_1c_set(uint32_t handle, int16_t value); /* 0x0154788c */
int16_t af_ctx_position_1e(uint32_t handle); /* 0x015478e8 */
void af_ctx_position_1e_set(uint32_t handle, int16_t value); /* 0x01547940 */
int16_t af_ctx_position_20(uint32_t handle); /* 0x0154799c */
void af_ctx_position_20_set(uint32_t context, int16_t value); /* 0x015479f4 */
int16_t af_ctx_position_22(uint32_t handle); /* 0x01547a50 */
void af_ctx_position_22_set(uint32_t context, int16_t value); /* 0x01547aa8 */
int16_t af_ctx_position_24(uint32_t handle); /* 0x01547b04 */
void af_ctx_position_24_set(uint32_t context, int16_t value); /* 0x01547b5c */
int16_t af_ctx_position_26(uint32_t handle); /* 0x01547bb8 */
void af_ctx_position_26_set(uint32_t context, int16_t value); /* 0x01547c10 */
int16_t af_ctx_position_28(uint32_t handle); /* 0x01547c6c */
void af_ctx_position_28_set(uint32_t context, int16_t value); /* 0x01547cc4 */
int16_t af_ctx_position_2a(uint32_t handle); /* 0x01547d20 */
void af_ctx_position_2a_set(uint32_t context, int16_t value); /* 0x01547d78 */
int16_t af_ctx_position_2c(uint32_t handle); /* 0x01547dd4 */
void af_ctx_position_2c_set(uint32_t context, int16_t value); /* 0x01547e2c */
uint32_t af_ctx_lens_row_index(uint32_t handle); /* 0x01547e88 */
void af_ctx_position_30_set(uint32_t context, uint32_t value); /* 0x01547ee0 */
uint32_t af_ctx_lens_block_word_34(uint32_t handle); /* 0x01547f3c */
void af_ctx_position_34_set(uint32_t context, uint32_t value); /* 0x01547f94 */
uint32_t af_ctx_lens_block_word_38(uint32_t handle); /* 0x01547ff0 */
void af_ctx_position_38_set(uint32_t context, uint32_t value); /* 0x01548048 */
uint32_t af_ctx_lens_block_word_3c(uint32_t handle); /* 0x015480a4 */
void af_ctx_position_3c_set(uint32_t context, uint32_t value); /* 0x015480fc */
struct af_context_block30 af_ctx_request_block_get(uint32_t handle); /* 0x01548158 */
uint32_t af_ctx_request_mode_get(uint32_t handle); /* 0x015481c4 */
void af_ctx_request_mode_set(uint32_t handle, uint32_t value); /* 0x0154821c */
uint32_t af_ctx_request_index_get(uint32_t handle); /* 0x01548278 */
void af_ctx_request_index_set(uint32_t handle, uint32_t value); /* 0x015482d0 */
void af_ctx_lens_position_get(uint32_t handle, void *out); /* 0x0154832c */
void af_ctx_lens_position_set(uint32_t handle, const void *value); /* 0x0154838c */
void af_ctx_value_copy_get(uint32_t handle, void *out); /* 0x015483e8 */
void af_ctx_value_copy_set(uint32_t handle, const void *value); /* 0x01548448 */
uint32_t af_ctx_word_3c(uint32_t handle); /* 0x015484a4 */
void af_ctx_value_3c_set(uint32_t handle, uint32_t value); /* 0x015484fc */
uint32_t af_ctx_section3_word_00(uint32_t handle); /* 0x015485dc */
uint32_t af_ctx_section3_word_1c(uint32_t handle); /* 0x01548858 */
uint64_t af_ctx_section3_qword_38(uint32_t handle); /* 0x0154890c */
uint8_t af_ctx_section3_byte_40(uint32_t handle); /* 0x015489c0 */
uint8_t af_ctx_section3_byte_41(uint32_t handle); /* 0x01548a74 */
uint8_t af_ctx_section3_byte_45(uint32_t handle); /* 0x01548bf4 */
uint16_t af_ctx_section3_half_46(uint32_t handle); /* 0x01548ca8 */
uint16_t af_ctx_section3_half_48(uint32_t handle); /* 0x01548d5c */
uint32_t af_ctx_value_by_gate(uint32_t handle); /* 0x01548e10 */
uint32_t af_ctx_session_query_88(uint32_t handle); /* 0x01548f14 */
uint32_t af_ctx_session_query_8c(uint32_t handle); /* 0x01548fc8 */
struct af_context_block_e8 af_ctx_area_block_get(uint32_t handle, uint32_t index); /* 0x0154907c */
uint32_t af_ctx_area_u16_00(uint32_t handle, uint32_t index); /* 0x015490f4 */
void af_ctx_area_half_00_set(uint32_t handle, uint32_t index, int16_t value); /* 0x0154915c */
uint32_t lens_calibration_56(uint32_t handle, uint32_t index); /* 0x015491d0 */
void af_ctx_area_u32_04_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x01549238 */
uint32_t af_ctx_area_word_8(uint32_t context, uint32_t index); /* 0x015492ac */
void af_ctx_area_u32_08_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x01549314 */
uint32_t af_ctx_area_u32_0c(uint32_t handle, uint32_t index); /* 0x01549388 */
void af_ctx_area_u32_0c_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x015493f0 */
uint32_t af_ctx_area_u16_10(uint32_t handle, uint32_t index); /* 0x01549464 */
void af_ctx_area_half_10_set(uint32_t handle, uint32_t index, int16_t value); /* 0x015494cc */
uint16_t af_ctx_half_bc(uint32_t context); /* 0x01549540 */
void af_ctx_set_half_bc(uint32_t handle, uint16_t value); /* 0x01549590 */
uint16_t af_ctx_half_be(uint32_t context); /* 0x015495e4 */
void af_ctx_set_half_be(uint32_t handle, uint16_t value); /* 0x01549634 */
uint32_t af_ctx_word_1cc(uint32_t handle); /* 0x01549688 */
void af_ctx_set_word_1cc(uint32_t handle, uint32_t value); /* 0x015496d8 */
uint16_t af_ctx_half_c0(uint32_t context); /* 0x0154972c */
void af_ctx_set_half_c0(uint32_t handle, uint16_t value); /* 0x0154977c */
uint32_t lens_calibration_54(uint32_t handle, uint32_t index); /* 0x015497d0 */
void af_ctx_area_half_12_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549838 */
uint32_t af_ctx_area_u16_38(uint32_t handle, uint32_t index); /* 0x015498ac */
void af_ctx_area_half_38_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549914 */
uint32_t af_ctx_area_u16_36(uint32_t handle, uint32_t index); /* 0x01549988 */
void af_ctx_area_half_36_set(uint32_t handle, uint32_t index, int16_t value); /* 0x015499f0 */
uint32_t af_ctx_area_u16_14(uint32_t handle, uint32_t index); /* 0x01549a64 */
void af_ctx_area_half_14_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549acc */
uint32_t af_ctx_area_u16_16(uint32_t handle, uint32_t index); /* 0x01549b40 */
void af_ctx_area_half_16_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549ba8 */
uint32_t af_ctx_area_u16_32(uint32_t handle, uint32_t index); /* 0x01549c1c */
void af_ctx_area_half_32_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549c84 */
uint32_t af_ctx_area_u16_34(uint32_t handle, uint32_t index); /* 0x01549cf8 */
void af_ctx_area_half_34_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549d60 */
uint32_t af_ctx_area_u16_18(uint32_t handle, uint32_t index); /* 0x01549dd4 */
void af_ctx_area_half_18_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549e3c */
uint32_t af_ctx_area_u16_1a(uint32_t handle, uint32_t index); /* 0x01549eb0 */
void af_ctx_area_half_1a_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549f18 */
uint32_t af_ctx_area_u16_1c(uint32_t handle, uint32_t index); /* 0x01549f8c */
void af_ctx_area_half_1c_set(uint32_t handle, uint32_t index, int16_t value); /* 0x01549ff4 */
uint32_t af_ctx_area_u16_20(uint32_t handle, uint32_t index); /* 0x0154a068 */
void af_ctx_area_half_20_set(uint32_t handle, uint32_t index, int16_t value); /* 0x0154a0d0 */
uint32_t af_ctx_area_u8_30(uint32_t handle, uint32_t index); /* 0x0154a144 */
uint32_t af_ctx_area_u32_24(uint32_t handle, uint32_t index); /* 0x0154a220 */
void af_ctx_area_u32_24_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154a288 */
uint32_t af_ctx_area_u32_28(uint32_t handle, uint32_t index); /* 0x0154a2fc */
void af_ctx_area_u32_28_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154a364 */
uint32_t af_ctx_area_u16_1e(uint32_t handle, uint32_t index); /* 0x0154a3d8 */
void af_ctx_area_half_1e_set(uint32_t handle, uint32_t index, int16_t value); /* 0x0154a440 */
uint32_t af_ctx_area_u32_2c(uint32_t handle, uint32_t index); /* 0x0154a4b4 */
void af_ctx_area_u32_2c_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154a51c */
uint32_t af_ctx_area_s7_u32_58(uint32_t handle, uint32_t index); /* 0x0154a900 */
void af_ctx_area_s7_u32_58_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154a968 */
uint32_t af_ctx_area_s7_u32_5c(uint32_t handle, uint32_t index); /* 0x0154a9dc */
void af_ctx_area_s7_u32_5c_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154aa44 */
uint32_t af_ctx_area_s7_u32_60(uint32_t handle, uint32_t index); /* 0x0154aab8 */
void af_ctx_area_s7_u32_60_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154ab20 */
uint32_t af_ctx_area_s7_u32_64(uint32_t handle, uint32_t index); /* 0x0154ab94 */
void af_ctx_area_s7_u32_64_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154abfc */
uint32_t af_ctx_area_s7_u32_68(uint32_t handle, uint32_t index); /* 0x0154ac70 */
void af_ctx_area_s7_u32_68_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154acd8 */
uint32_t af_ctx_area_s7_u16_8c(uint32_t handle, uint32_t index); /* 0x0154ad4c */
uint64_t af_ctx_area_s7_u64_90(uint32_t handle, uint32_t index); /* 0x0154ae28 */
uint32_t af_ctx_area_s7_u32_98(uint32_t handle, uint32_t index); /* 0x0154af04 */
void af_ctx_area_s7_u32_98_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154af6c */
uint32_t af_ctx_area_s8_u16_a0(uint32_t handle, uint32_t index); /* 0x0154afe0 */
uint32_t af_ctx_area_s8_u16_a2(uint32_t handle, uint32_t index); /* 0x0154b0bc */
uint16_t af_ctx_area_drive_u16_a4(uint32_t handle, uint32_t index); /* 0x0154b198 */
uint32_t af_ctx_area_drive_u32_cc(uint32_t handle, uint32_t index); /* 0x0154b274 */
void af_ctx_area_drive_set_u32_cc(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b2dc */
uint32_t af_ctx_area_drive_u32_d0(uint32_t handle, uint32_t index); /* 0x0154b350 */
void af_ctx_area_drive_set_u32_d0(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b3b8 */
uint32_t af_ctx_area_s8_u32_a8(uint32_t handle, uint32_t index); /* 0x0154b42c */
void af_ctx_area_sec8_set_u32_a8(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b494 */
uint32_t af_ctx_area_s8_u32_ac(uint32_t handle, uint32_t index); /* 0x0154b508 */
void af_ctx_area_sec8_set_u32_ac(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b570 */
uint32_t af_ctx_area_s8_u32_b0(uint32_t handle, uint32_t index); /* 0x0154b5e4 */
void af_ctx_area_sec8_set_u32_b0(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b64c */
uint32_t af_ctx_area_drive_u32_c8(uint32_t handle, uint32_t index); /* 0x0154b6c0 */
void af_ctx_area_drive_set_u32_c8(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b728 */
uint32_t af_ctx_area_s8_u32_b4(uint32_t handle, uint32_t index); /* 0x0154b79c */
void af_ctx_area_sec8_set_u32_b4(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b804 */
uint32_t af_ctx_area_s8_u32_b8(uint32_t handle, uint32_t index); /* 0x0154b878 */
void af_ctx_area_sec8_set_u32_b8(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b8e0 */
uint32_t af_ctx_area_s8_u32_bc(uint32_t handle, uint32_t index); /* 0x0154b954 */
void af_ctx_area_sec8_set_u32_bc(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154b9bc */
uint32_t af_ctx_area_drive_u32_c0(uint32_t handle, uint32_t index); /* 0x0154ba30 */
void af_ctx_area_drive_set_u32_c0(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154ba98 */
uint32_t af_ctx_area_drive_u32_c4(uint32_t handle, uint32_t index); /* 0x0154bb0c */
void af_ctx_area_drive_set_u32_c4(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154bb74 */
uint32_t frame_drive_class(uint32_t handle, uint32_t index); /* 0x0154bbe8 */
void af_ctx_area_drive_set_u32_d4(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154bc50 */
uint32_t af_ctx_area_drive_u32_d8(uint32_t handle, uint32_t index); /* 0x0154bcc4 */
void af_ctx_area_drive_set_u32_d8(uint32_t handle, uint32_t index, uint32_t value); /* 0x0154bd2c */
uint32_t frame_aperture_direct(uint32_t handle, uint32_t index); /* 0x0154c034 */
void af_ctx_area_half_44_set(uint32_t handle, uint32_t index, int16_t value); /* 0x0154c09c */
uint32_t af_ctx_word_6d8(uint32_t handle); /* 0x0154c964 */
void af_ctx_set_word_6d8(uint32_t handle, uint32_t value); /* 0x0154c9bc */
uint32_t af_ctx_word_6e0(uint32_t handle); /* 0x0154ca18 */
void af_ctx_set_word_6e0(uint32_t handle, uint32_t value); /* 0x0154ca70 */
struct af_context_pair af_ctx_query_pair_6e4(uint32_t handle); /* 0x0154cacc */
void af_ctx_set_query_pair_6e4(uint32_t handle, const struct af_context_pair *value); /* 0x0154cb24 */
uint32_t af_ctx_word_6f4(uint32_t handle); /* 0x0154cb80 */
void af_ctx_set_word_6f4(uint32_t handle, uint32_t value); /* 0x0154cbd8 */
uint32_t af_ctx_word_6f8(uint32_t handle); /* 0x0154cc34 */
void af_ctx_set_word_6f8(uint32_t handle, uint32_t value); /* 0x0154cc8c */
uint32_t af_ctx_word_6fc(uint32_t handle); /* 0x0154cce8 */
void af_ctx_set_word_6fc(uint32_t handle, uint32_t value); /* 0x0154cd40 */
uint32_t af_ctx_word_700(uint32_t handle); /* 0x0154cd9c */
void af_ctx_set_word_700(uint32_t handle, uint32_t value); /* 0x0154cdf4 */
struct af_context_pair af_ctx_query_pair_708(uint32_t handle); /* 0x0154ce50 */
void af_ctx_set_query_pair_708(uint32_t handle, const struct af_context_pair *value); /* 0x0154cea8 */
uint64_t af_ctx_qword_718(uint32_t handle); /* 0x0154cf04 */
void af_ctx_set_qword_718(uint32_t handle, const uint64_t *value); /* 0x0154cf5c */
uint64_t af_ctx_qword_720(uint32_t handle); /* 0x0154cfb8 */
void af_ctx_set_qword_720(uint32_t handle, uint64_t value); /* 0x0154d010 */
uint32_t af_ctx_word_728(uint32_t handle); /* 0x0154d06c */
void af_ctx_set_word_728(uint32_t handle, uint32_t value); /* 0x0154d0c4 */
uint32_t af_ctx_word_72c(uint32_t handle); /* 0x0154d120 */
void af_ctx_set_word_72c(uint32_t handle, uint32_t value); /* 0x0154d178 */
uint32_t af_ctx_word_730(uint32_t handle); /* 0x0154d1d4 */
void af_ctx_set_word_730(uint32_t handle, uint32_t value); /* 0x0154d22c */
void af_ctx_set_block_738(uint32_t handle, const void *value); /* 0x0154d2e8 */
void unit_state_reset_pair(void); /* 0x0154d644 */
void af_unit_state_get(uint32_t handle, void *out); /* 0x0154d65c */
void af_unit_state_set(uint32_t handle, const void *in); /* 0x0154d680 */
void af_unit_state_word1_set(uint32_t handle, uint32_t value); /* 0x0154d6c8 */
void af_unit_state_word_300_set(uint32_t handle, uint32_t value); /* 0x0154d6f8 */
void af_unit_block_a_get(uint32_t handle, void *out); /* 0x0154d794 */
void af_unit_block_a_set(uint32_t handle, const void *in); /* 0x0154d7b4 */
void af_unit_block_b_get(uint32_t handle, void *out); /* 0x0154d7f8 */
void af_unit_block_b_set(uint32_t handle, const void *in); /* 0x0154d810 */
void af_unit_descriptor_get(uint32_t handle, void *out); /* 0x0154d84c */
void af_unit_descriptor_set(uint32_t handle, const void *in); /* 0x0154d894 */
uint32_t af_unit_descriptor_word_00(void); /* 0x0154d900 */
void af_unit_descriptor_word_00_set(uint32_t context, uint32_t value); /* 0x0154d90c */
uint32_t af_unit_descriptor_word_40(uint32_t handle); /* 0x0154d93c */
void af_unit_descriptor_word_40_set(uint32_t context, uint32_t value); /* 0x0154d948 */
uint32_t af_unit_descriptor_flag_a(uint32_t handle); /* 0x0154d978 */
uint32_t af_unit_descriptor_flag_b(uint32_t handle); /* 0x0154d9b4 */
void af_unit_descriptor_flag_b_store(uint32_t context, uint32_t value); /* 0x0154d9c0 */
void af_unit_descriptor_word_4c_set(uint32_t context, uint32_t value); /* 0x0154d9fc */
uint32_t af_unit_kind8_descriptor_refresh_load(void); /* 0x0154da2c */
uint32_t af_unit_kind8_descriptor_refresh_load_2(void); /* 0x0154daa4 */
void af_unit_mode_lookup_get(uint32_t handle, void *out); /* 0x0154dae0 */
void af_context_descriptor_get(uint32_t handle, void *out); /* 0x0154db54 */
void af_context_descriptor_set(uint32_t handle, const void *in); /* 0x0154db7c */
uint32_t af_context_word_468_get(uint32_t handle); /* 0x0154dbf8 */
void af_context_word_468_set(uint32_t handle, uint32_t value); /* 0x0154dc04 */
void af_area_list_descriptor_get(uint32_t handle, void *out); /* 0x0154dc34 */
void af_area_list_descriptor_set(uint32_t context, const void *request); /* 0x0154dc5c */
const uint8_t *af_history_entry(uint32_t handle, uint32_t index); /* 0x0154dc9c */
uint32_t af_history_newest_index(void); /* 0x0154dd6c */
void af_history_newest_index_clear(uint32_t context); /* 0x0154dd78 */
void af_ctx_descriptor_item_get(uint32_t context, uint64_t *out); /* 0x0154dd9c */
void af_unit_qword_1554_set(uint32_t context, const uint64_t *value); /* 0x0154ddb8 */
void af_unit_word_1ec0_set(uint32_t context, uint32_t value); /* 0x0154de04 */
void af_unit_size_pair_get(uint32_t context, uint64_t *out); /* 0x0154de34 */
void af_ctx_descriptor_item_set(uint32_t context, const uint64_t *in); /* 0x0154de50 */
void af_unit_word_1ecc_set(uint32_t context, uint32_t value); /* 0x0154de9c */
void af_unit_word_1ed0_get(uint32_t context, uint32_t *out); /* 0x0154decc */
void af_unit_word_1ed0_set(uint32_t context, const uint32_t *value); /* 0x0154dedc */
uint32_t af_unit_orientation_get(uint32_t context); /* 0x0154df10 */
void af_unit_orientation_set(uint32_t context, int32_t mode); /* 0x0154df1c */
void af_ctx_subject_request_fill(uint32_t context, uint32_t *out); /* 0x0154df4c */
void af_unit_subject_word_set(uint32_t context, const uint32_t *value); /* 0x0154df5c */
uint64_t af_unit_qword_1ed8_get(void); /* 0x0154df90 */
void af_unit_qword_1ed8_set(uint32_t context, const uint64_t *value); /* 0x0154df9c */
uint64_t af_ctl_start_duration_get(uint32_t context); /* 0x0154e1ec */
uint64_t ae_exposure_callback_get(void); /* 0x0154e228 */
uint64_t af_unit_callback_get(void); /* 0x0154e264 */
uint64_t af_unit_qword_550_get(void); /* 0x0154e2dc */
uint32_t af_unit_word_584_get(void); /* 0x0154e4d4 */
void af_unit_word_584_store(uint32_t context, uint32_t value); /* 0x0154e4e0 */
uint32_t af_unit_word_588_get(void); /* 0x0154e510 */
struct af_unit_flags_block af_unit_flags_block_get(void); /* 0x0154e54c */
struct af_unit_wide_block af_unit_wide_pair_get(void); /* 0x0154e5c0 */
void af_unit_state_store_5c8(uint32_t handle, const struct AfUnitStateWord5c8 *value); /* 0x0154e640 */
void af_unit_half_690_set(uint32_t context, int16_t value); /* 0x0154ebd8 */
void af_unit_block_6a0_set(uint32_t context, const void *block); /* 0x0154ed20 */
uint32_t af_unit_word_b20_get(uint32_t context); /* 0x0154f30c */
uint32_t af_unit_word_b24_get(uint32_t context); /* 0x0154f348 */
uint16_t af_unit_half_b28_get(uint32_t context); /* 0x0154f384 */
uint16_t af_unit_half_b2a_get(uint32_t context); /* 0x0154f3c0 */
uint16_t af_unit_half_b30_get(uint32_t context); /* 0x0154f4b0 */
uint16_t af_unit_half_b32_get(uint32_t context); /* 0x0154f528 */
uint32_t af_ctx_temperature_kind(void); /* 0x0154f5a0 */
uint16_t af_unit_exposure_word_get(uint32_t context); /* 0x0154f654 */
uint32_t global_word_02542460_get(void); /* 0x0154f744 */
void af_frame_info_store(uint32_t context, const void *in); /* 0x0154f9e8 */
void af_frame_info_prepare(void); /* 0x0154fa34 */
uint32_t frame_rate_class(uint32_t context); /* 0x0154faa8 */
int32_t af_unit_value_b70_get(uint32_t context); /* 0x0154fb20 */
int32_t af_unit_value_b90_get(void); /* 0x0154fb5c */
uint16_t af_unit_half_b8c_get(void); /* 0x0154fb98 */
uint32_t af_ctx_mode_gate_body_load(void); /* 0x0154fdf0 */
struct af_context_pair af_ctx_area_s7_pair_6c(uint32_t handle, uint32_t index); /* 0x0154fe2c */
struct af_context_pair af_ctx_area_s7_pair_7c(uint32_t handle, uint32_t index); /* 0x0154ff08 */
void af_unit_frame_info_set(uint32_t context, const void *in); /* 0x0155052c */
uint64_t af_unit_qword_c68(void); /* 0x01550a5c */
void af_unit_state_store_word_c90(uint32_t handle, uint32_t value); /* 0x01550b58 */
void af_unit_capability_block_set(uint32_t context, const void *block); /* 0x01550c3c */
void af_unit_capability_block_get(uint32_t context, void *out); /* 0x01550c80 */
uint32_t af_ctx_word_164(uint32_t handle); /* 0x01550d14 */
void af_ctx_set_word_164(uint32_t handle, uint32_t value); /* 0x01550d64 */
uint32_t af_ctx_word_168(uint32_t handle); /* 0x01550db8 */
void af_ctx_set_word_168(uint32_t handle, uint32_t value); /* 0x01550e08 */
void af_ctx_get_block_2c9(uint32_t handle, void *out); /* 0x01550e5c */
void af_ctx_set_block_2c9(uint32_t handle, const void *value); /* 0x01550eb4 */
void af_ctx_get_block_2cd(uint32_t handle, void *out); /* 0x01550f08 */
void af_ctx_set_block_2cd(uint32_t handle, const void *value); /* 0x01550f60 */
uint8_t af_ctx_byte_2c8(uint32_t context); /* 0x01550fb4 */
void af_ctx_set_byte_2c8(uint32_t handle, int8_t value); /* 0x01551004 */
uint8_t af_ctx_byte_2c1(uint32_t handle); /* 0x01551058 */
void af_ctx_set_byte_2c1(uint32_t handle, uint8_t value); /* 0x015510a8 */
uint32_t af_ctx_word_244(uint32_t handle); /* 0x015510fc */
void af_ctx_set_word_244(uint32_t handle, uint32_t value); /* 0x0155114c */
uint32_t af_ctx_word_16c(uint32_t context); /* 0x015511a0 */
void af_ctx_set_word_16c(uint32_t handle, uint32_t value); /* 0x015511f0 */
uint32_t af_ctx_word_170(uint32_t handle); /* 0x01551244 */
void af_ctx_set_word_170(uint32_t handle, uint32_t value); /* 0x01551294 */
uint32_t af_ctx_word_178(uint32_t context); /* 0x015512e8 */
void af_ctx_set_word_178(uint32_t handle, uint32_t value); /* 0x01551338 */
uint32_t af_ctx_word_248(uint32_t handle); /* 0x0155138c */
void af_ctx_set_word_248(uint32_t handle, uint32_t value); /* 0x015513dc */
uint32_t af_ctx_word_24c(uint32_t handle); /* 0x01551430 */
void af_ctx_set_word_24c(uint32_t handle, uint32_t value); /* 0x01551480 */
uint32_t af_ctx_word_17c(uint32_t handle); /* 0x015514d4 */
void af_ctx_set_word_17c(uint32_t handle, uint32_t value); /* 0x01551524 */
uint32_t af_ctx_word_174(uint32_t handle); /* 0x01551578 */
void af_ctx_set_word_174(uint32_t handle, uint32_t value); /* 0x015515c8 */
uint32_t af_ctx_word_250(uint32_t handle); /* 0x0155161c */
void af_ctx_set_word_250(uint32_t handle, uint32_t value); /* 0x0155166c */
uint32_t af_ctx_word_254(uint32_t handle); /* 0x015516c0 */
void af_ctx_set_word_254(uint32_t handle, uint32_t value); /* 0x01551710 */
uint32_t af_ctx_word_258(uint32_t handle); /* 0x01551764 */
void af_ctx_set_word_258(uint32_t handle, uint32_t value); /* 0x015517b4 */
uint32_t af_ctx_word_180(uint32_t handle); /* 0x01551808 */
void af_ctx_set_word_180(uint32_t handle, uint32_t value); /* 0x01551858 */
uint32_t af_ctx_word_25c(uint32_t context); /* 0x015518ac */
void af_ctx_set_word_25c(uint32_t handle, uint32_t value); /* 0x015518fc */
uint32_t af_ctx_word_188(uint32_t context); /* 0x01551950 */
void af_ctx_set_word_188(uint32_t handle, uint32_t value); /* 0x015519a0 */
uint32_t af_ctx_word_18c(uint32_t handle); /* 0x015519f4 */
void af_ctx_set_word_18c(uint32_t handle, uint32_t value); /* 0x01551a44 */
uint32_t af_ctx_word_190(uint32_t handle); /* 0x01551a98 */
void af_ctx_source_records(uint32_t handle, void *records); /* 0x01551ae8 */
void af_ctx_set_block_34(uint32_t handle, const void *value); /* 0x01551b40 */
uint32_t af_ctx_word_10c(uint32_t context); /* 0x01551c40 */
void af_ctx_set_word_10c(uint32_t handle, uint32_t value); /* 0x01551c90 */
void af_ctx_mark_word_10c_rise(uint32_t handle, uint32_t value); /* 0x01551ce4 */
void af_ctx_set_word_190(uint32_t handle, uint32_t value); /* 0x01551d38 */
uint8_t af_ctx_byte_2d1(uint32_t handle); /* 0x01551d8c */
void af_ctx_set_byte_2d1(uint32_t handle, uint8_t value); /* 0x01551ddc */
uint8_t af_ctx_byte_2d2(uint32_t handle); /* 0x01551e30 */
void af_ctx_set_byte_2d2(uint32_t handle, uint8_t value); /* 0x01551e80 */
uint32_t af_ctx_word_2d4(uint32_t handle); /* 0x01551ed4 */
void af_ctx_set_word_2d4(uint32_t handle, uint32_t value); /* 0x01551f24 */
uint8_t af_ctx_byte_2d8(uint32_t handle); /* 0x01551f78 */
void af_ctx_set_byte_2d8(uint32_t handle, uint8_t value); /* 0x01551fc8 */
uint32_t af_ctx_word_260(uint32_t context); /* 0x0155201c */
void af_ctx_set_word_260(uint32_t handle, uint32_t value); /* 0x0155206c */
uint32_t af_ctx_word_264(uint32_t handle); /* 0x015520c0 */
void af_ctx_set_word_264(uint32_t handle, uint32_t value); /* 0x01552110 */
uint32_t af_ctx_word_194(uint32_t handle); /* 0x01552164 */
void af_ctx_set_word_194(uint32_t handle, uint32_t value); /* 0x015521b4 */
uint32_t af_ctx_word_198(uint32_t handle); /* 0x01552208 */
void af_ctx_set_word_198(uint32_t handle, uint32_t value); /* 0x01552258 */
uint32_t af_ctx_word_110(uint32_t handle); /* 0x015522ac */
void af_ctx_set_word_110(uint32_t handle, uint32_t value); /* 0x015522fc */
uint32_t af_ctx_word_114(uint32_t context); /* 0x01552350 */
void af_ctx_set_word_114(uint32_t handle, uint32_t value); /* 0x015523a0 */
uint32_t af_ctx_word_118(uint32_t context); /* 0x015523f4 */
void af_ctx_set_word_118(uint32_t handle, uint32_t value); /* 0x01552444 */
uint32_t af_ctx_word_11c(uint32_t context); /* 0x01552498 */
void af_ctx_set_word_11c(uint32_t handle, uint32_t value); /* 0x015524e8 */
uint16_t af_ctx_half_ba(uint32_t context); /* 0x0155253c */
void af_ctx_set_half_ba(uint32_t handle, uint16_t value); /* 0x0155258c */
uint8_t af_ctx_byte_2c2(uint32_t context); /* 0x015525e0 */
void af_ctx_set_byte_2c2(uint32_t handle, uint8_t value); /* 0x01552630 */
uint32_t af_ctx_word_7c(uint32_t context); /* 0x01552684 */
void af_ctx_set_word_7c(uint32_t handle, const uint32_t *value); /* 0x015526d4 */
uint8_t af_ctx_byte_2c3(uint32_t context); /* 0x01552728 */
void af_ctx_set_byte_2c3(uint32_t handle, uint8_t value); /* 0x01552778 */
uint8_t af_ctx_byte_268(uint32_t context); /* 0x015527cc */
void af_ctx_set_word_268(uint32_t handle, uint32_t value); /* 0x01552820 */
uint8_t af_ctx_byte_26c(uint32_t context); /* 0x01552874 */
void af_ctx_set_word_26c(uint32_t handle, uint32_t value); /* 0x015528c8 */
uint32_t af_ctx_active_cell_value_get(uint32_t handle); /* 0x0155291c */
void af_ctx_set_selected_cell_state(uint32_t handle, uint32_t value); /* 0x0155296c */
uint32_t af_ctx_word_270(uint32_t context); /* 0x015529c0 */
void af_ctx_set_word_270(uint32_t handle, uint32_t value); /* 0x01552a10 */
uint32_t af_ctx_word_19c(uint32_t handle); /* 0x01552a64 */
void af_ctx_set_word_19c(uint32_t handle, uint32_t value); /* 0x01552ab4 */
uint32_t af_ctx_word_d0(uint32_t context); /* 0x01552b08 */
void af_ctx_set_word_d0(uint32_t handle, uint32_t value); /* 0x01552b58 */
void af_ctx_area_slot_table_copy(uint32_t handle, int16_t table[9]); /* 0x01552bac */
void af_ctx_set_block_9c(uint32_t handle, const void *value); /* 0x01552c04 */
uint8_t af_ctx_byte_d5(uint32_t context); /* 0x01552c58 */
void af_ctx_set_byte_d5(uint32_t handle, uint8_t value); /* 0x01552ca8 */
uint32_t af_ctx_word_1a0(uint32_t handle); /* 0x01552cfc */
void af_ctx_set_word_1a0(uint32_t handle, uint32_t value); /* 0x01552d4c */
uint8_t af_ctx_byte_d6(uint32_t context); /* 0x01552da0 */
void af_ctx_set_byte_d6(uint32_t handle, uint8_t value); /* 0x01552df0 */
void af_unit_context_block_set(uint32_t context, const void *in); /* 0x01552e94 */
void af_unit_context_block_get(uint32_t context, void *out); /* 0x01552ed4 */
void af_unit_entry_f70_set(uint32_t handle, uint32_t index, const uint64_t *value); /* 0x01552fec */
void ae_s1_result_read(uint32_t handle, void *record); /* 0x015530b4 */
void ae_s1_result_publish(uint32_t unused_context, const void *record); /* 0x01553110 */
uint32_t frame_global_flag(void); /* 0x01553178 */
uint32_t af_unit_value_ffc_get(uint32_t context); /* 0x0155322c */
uint32_t af_unit_value_ff8_get(uint32_t context); /* 0x01553268 */
void af_unit_setting_1058_set(uint32_t context, uint32_t value); /* 0x01553360 */
uint32_t af_unit_setting_1058_get(uint32_t context); /* 0x01553390 */
void af_unit_setting_105c_set(uint32_t context, uint32_t value); /* 0x0155339c */
uint32_t af_unit_setting_105c_get(uint32_t context); /* 0x015533cc */
void af_unit_word_2970_set(uint32_t handle, uint32_t value); /* 0x015533d8 */
void af_unit_word_2974_set(uint32_t handle, uint32_t value); /* 0x01553414 */
void af_unit_word_2978_set(uint32_t handle, uint32_t value); /* 0x01553450 */
uint32_t af_unit_word_29d8_get(void); /* 0x015536c8 */
struct AfUnitPair10ac af_unit_pair_10ac_get(uint32_t context); /* 0x0155378c */
void af_unit_word_10bc_set(uint32_t context, uint32_t value); /* 0x015537e8 */
uint32_t af_unit_word_2dfc_get(void); /* 0x01553980 */
uint32_t af_unit_word_2e00_get(void); /* 0x015539bc */
void global_block_02542e1c_copy(uint32_t context, void *out); /* 0x01553afc */
void global_block_025437fc_copy(uint64_t arg0, void *arg1); /* 0x01553b88 */
void af_unit_word_2e60_set(uint32_t handle, const uint32_t *pair); /* 0x01553bbc */
uint32_t af_unit_word_2e54_get(void); /* 0x01553f60 */
uint32_t af_ctx_word_2c4(uint32_t handle); /* 0x01553f6c */
void af_ctx_set_word_2c4(uint32_t handle, uint32_t value); /* 0x01553fbc */
uint32_t af_ctx_word_1a4(uint32_t handle); /* 0x01554010 */
void af_ctx_set_word_1a4(uint32_t handle, uint32_t value); /* 0x01554060 */
uint32_t af_ctx_word_278(uint32_t context); /* 0x015540b4 */
void af_ctx_set_word_278(uint32_t handle, uint32_t value); /* 0x01554104 */
uint32_t af_ctx_word_1c0(uint32_t handle); /* 0x01554158 */
void af_ctx_set_word_1c0(uint32_t handle, uint32_t value); /* 0x015541a8 */
uint32_t af_ctx_word_1c4(uint32_t handle); /* 0x015541fc */
void af_ctx_set_word_1c4(uint32_t handle, uint32_t value); /* 0x0155424c */
uint32_t af_ctx_word_2b0(uint32_t handle); /* 0x015542a0 */
void af_ctx_set_word_2b0(uint32_t handle, uint32_t value); /* 0x015542f0 */
uint32_t af_ctx_word_2b4(uint32_t handle); /* 0x01554344 */
void af_ctx_set_word_2b4(uint32_t handle, uint32_t value); /* 0x01554394 */
uint32_t af_ctx_word_1a8(uint32_t context); /* 0x015543e8 */
void af_ctx_set_word_1a8(uint32_t handle, uint32_t value); /* 0x01554438 */
uint32_t af_ctx_word_1ac(uint32_t handle); /* 0x0155448c */
void af_ctx_set_word_1ac(uint32_t handle, uint32_t value); /* 0x015544dc */
uint32_t af_ctx_word_27c(uint32_t handle); /* 0x01554530 */
void af_ctx_set_word_27c(uint32_t handle, uint32_t value); /* 0x01554580 */
uint64_t af_ctx_requester_830(uint32_t handle); /* 0x01554690 */
uint32_t af_ctx_word_1b0(uint32_t handle); /* 0x015547e8 */
void af_ctx_set_word_1b0(uint32_t handle, uint32_t value); /* 0x01554838 */
uint32_t af_ctx_word_1b4(uint32_t handle); /* 0x0155488c */
void af_ctx_set_word_1b4(uint32_t handle, uint32_t value); /* 0x015548dc */
uint32_t af_ctx_word_1b8(uint32_t handle); /* 0x01554930 */
void af_ctx_set_word_1b8(uint32_t handle, uint32_t value); /* 0x01554980 */
uint32_t af_ctx_word_1bc(uint32_t handle); /* 0x015549d4 */
void af_ctx_set_word_1bc(uint32_t handle, uint32_t value); /* 0x01554a24 */
uint32_t af_ctx_word_280(uint32_t handle); /* 0x01554a78 */
void af_ctx_set_word_280(uint32_t handle, uint32_t value); /* 0x01554ac8 */
uint32_t af_unit_value_3884_get(void); /* 0x01554b1c */
void af_unit_value_3884_set(uint32_t handle, uint32_t value); /* 0x01554b28 */
void af_unit_two_phase_flag_set(uint32_t handle, uint32_t value); /* 0x01554be4 */
uint32_t af_unit_two_phase_flag(void); /* 0x01554c14 */
uint32_t af_ctx_word_2dc(uint32_t handle); /* 0x01554c20 */
void af_ctx_set_word_2dc(uint32_t handle, uint32_t value); /* 0x01554c70 */
uint32_t af_ctx_word_2e0(uint32_t handle); /* 0x01554cc4 */
void af_ctx_set_word_2e0(uint32_t handle, uint32_t value); /* 0x01554d14 */
uint32_t af_ctx_word_1c8(uint32_t context); /* 0x01554d68 */
void af_ctx_set_word_1c8(uint32_t handle, uint32_t value); /* 0x01554db8 */
uint32_t af_ctx_word_284(uint32_t handle); /* 0x01554e0c */
void af_ctx_set_word_284(uint32_t handle, uint32_t value); /* 0x01554e5c */
uint32_t af_ctx_word_184(uint32_t context); /* 0x01554eb0 */
void af_ctx_set_word_184(uint32_t handle, uint32_t value); /* 0x01554f00 */
uint32_t af_ctx_word_1d0(uint32_t context); /* 0x01554f54 */
void af_ctx_set_word_1d0(uint32_t handle, uint32_t value); /* 0x01554fa4 */
uint32_t af_ctx_word_288(uint32_t handle); /* 0x01554ff8 */
void af_ctx_set_word_288(uint32_t handle, uint32_t value); /* 0x01555048 */
uint32_t af_ctx_word_294(uint32_t handle); /* 0x0155509c */
void af_ctx_set_word_294(uint32_t handle, uint32_t value); /* 0x015550ec */
uint16_t af_ctx_half_2bc(uint32_t handle); /* 0x01555140 */
void af_ctx_set_half_2bc(uint32_t handle, uint16_t value); /* 0x01555190 */
uint16_t af_ctx_half_2be(uint32_t handle); /* 0x015551e4 */
void af_ctx_set_half_2be(uint32_t handle, uint16_t value); /* 0x01555234 */
uint32_t af_ctx_word_28c(uint32_t context); /* 0x01555288 */
void af_ctx_set_word_28c(uint32_t handle, uint32_t value); /* 0x015552d8 */
uint32_t af_ctx_word_1d4(uint32_t context); /* 0x0155532c */
void af_ctx_set_word_1d4(uint32_t handle, uint32_t value); /* 0x0155537c */
uint32_t af_ctx_word_2e4(uint32_t handle); /* 0x015553d0 */
void af_ctx_set_word_2e4(uint32_t handle, uint32_t value); /* 0x01555420 */
uint32_t af_ctx_word_1d8(uint32_t handle); /* 0x01555474 */
void af_ctx_set_word_1d8(uint32_t handle, uint32_t value); /* 0x015554c4 */
uint32_t af_ctx_word_290(uint32_t handle); /* 0x01555518 */
void af_ctx_set_word_290(uint32_t handle, uint32_t value); /* 0x01555568 */
uint32_t af_ctx_word_1dc(uint32_t handle); /* 0x015555bc */
void af_ctx_set_word_1dc(uint32_t handle, uint32_t value); /* 0x0155560c */
uint32_t af_ctx_word_29c(uint32_t context); /* 0x01555660 */
void af_ctx_set_word_29c(uint32_t handle, uint32_t value); /* 0x015556b0 */
uint32_t af_ctx_word_1e0(uint32_t handle); /* 0x01555704 */
void af_ctx_set_word_1e0(uint32_t handle, uint32_t value); /* 0x01555754 */
uint32_t af_ctx_word_1e4(uint32_t handle); /* 0x015557a8 */
void af_ctx_set_word_1e4(uint32_t handle, uint32_t value); /* 0x015557f8 */
uint32_t af_ctx_word_1e8(uint32_t handle); /* 0x0155584c */
void af_ctx_set_word_1e8(uint32_t handle, uint32_t value); /* 0x0155589c */
uint32_t af_unit_word_29e4_get(void); /* 0x0155595c */
void af_unit_aux_block_set(uint32_t context, const void *block); /* 0x01555968 */
uint8_t *af_context_aux_block_base(void); /* 0x015559ac */
uint64_t af_unit_qword_2df0_get(void); /* 0x015559ec */
uint32_t af_ctx_word_1ec(uint32_t context); /* 0x015559f8 */
void af_ctx_set_word_1ec(uint32_t handle, uint32_t value); /* 0x01555a48 */
uint32_t af_ctx_word_2a0(uint32_t handle); /* 0x01555a9c */
void af_ctx_set_word_2a0(uint32_t handle, uint32_t value); /* 0x01555aec */
uint32_t af_ctx_word_2a4(uint32_t handle); /* 0x01555b40 */
void af_ctx_set_word_2a4(uint32_t handle, uint32_t value); /* 0x01555b90 */
uint64_t af_ctx_flags_2f0(uint32_t handle); /* 0x01555be4 */
void af_ctx_set_flags_2f0(uint32_t handle, uint64_t value); /* 0x01555c34 */
uint32_t af_ctx_word_1f0(uint32_t handle); /* 0x01555c88 */
void af_ctx_set_word_1f0(uint32_t handle, uint32_t value); /* 0x01555cd8 */
uint64_t af_ctx_u16x3_80(uint32_t context); /* 0x01555d2c */
void af_ctx_set_u16x3_80(uint32_t handle, uint64_t value); /* 0x01555da0 */
uint32_t af_ctx_word_2a8(uint32_t context); /* 0x01555df4 */
void af_ctx_set_word_2a8(uint32_t handle, uint32_t value); /* 0x01555e44 */
uint64_t af_ctx_qword_4(uint32_t context); /* 0x01555e98 */
void af_ctx_set_qword_4(uint32_t handle, uint64_t value); /* 0x01555ee8 */
uint32_t af_ctx_word_1f4(uint32_t context); /* 0x01555f3c */
void af_ctx_set_word_1f4(uint32_t handle, uint32_t value); /* 0x01555f8c */
uint32_t af_ctx_word_2ac(uint32_t handle); /* 0x01555fe0 */
void af_ctx_set_word_2ac(uint32_t handle, uint32_t value); /* 0x01556030 */
uint32_t af_ctx_word_1f8(uint32_t handle); /* 0x01556084 */
void af_ctx_set_word_1f8(uint32_t handle, uint32_t value); /* 0x015560d4 */
uint32_t af_ctx_word_1fc(uint32_t handle); /* 0x01556128 */
void af_ctx_set_word_1fc(uint32_t handle, uint32_t value); /* 0x01556178 */
uint32_t af_ctx_word_2e8(uint32_t handle); /* 0x015561cc */
void af_ctx_set_word_2e8(uint32_t handle, uint32_t value); /* 0x0155621c */
uint32_t af_ctx_word_200(uint32_t context); /* 0x01556270 */
void af_ctx_set_word_200(uint32_t handle, uint32_t value); /* 0x015562c0 */
uint32_t af_ctx_area_s8_u32_dc(uint32_t handle, uint32_t index); /* 0x01556314 */
void af_ctx_area_sec8_set_u32_dc(uint32_t handle, uint32_t index, uint32_t value); /* 0x0155637c */
uint32_t af_ctx_area_u32_e0(uint32_t handle, uint32_t index); /* 0x015563f0 */
void af_ctx_area_u32_e0_set(uint32_t handle, uint32_t index, uint32_t value); /* 0x01556458 */
uint32_t af_ctx_word_2b8(uint32_t context); /* 0x015564cc */
void af_ctx_set_word_2b8(uint32_t handle, uint32_t value); /* 0x0155651c */
void af_context_apply_flagged_fields(uint32_t handle, const uint8_t *source); /* 0x01556570 */
uint32_t af_handle_create(uint32_t kind, const void *template_data); /* 0x015582e8 */
void handle_release(uint32_t handle); /* 0x01558380 */
uint32_t af_token_compose(uint32_t handle, uint32_t field6, uint32_t field2, uint32_t top_byte); /* 0x015584a0 */
uint32_t af_context_section_writable(uint32_t handle, uint32_t section); /* 0x01558584 */
uint32_t af_context_section_readable(uint32_t handle, uint32_t section); /* 0x015585e8 */
uint32_t pack_two_nibbles(uint32_t high, uint32_t low); /* 0x0155864c */
uint32_t af_lens_work_context_constant(void); /* 0x0155865c */
uint32_t af_context_handle_entry(uint32_t handle); /* 0x01558664 */
uint32_t af_context_handle_serial(uint32_t handle); /* 0x0155866c */
uint32_t af_context_handle_section_tag(uint32_t handle); /* 0x01558674 */
uint32_t af_context_handle_write_bit(uint32_t handle); /* 0x0155867c */
uint32_t af_handle_allocate_value(void); /* 0x0155868c */
uint32_t af_handle_kind_slot(uint32_t kind); /* 0x015586e8 */
_Bool af_context_handle_valid(uint32_t handle); /* 0x01558770 */
uint32_t af_ctx_pick_cell(const uint8_t *record); /* 0x015587ac */
void base_record_flags_mark(uint8_t *record, uint64_t flag); /* 0x015589b8 */
uint32_t base_record_flags_all_set(const uint8_t *record, uint64_t mask); /* 0x01558a0c */
void context_copy_310_clear_flags(uint8_t *destination, const uint8_t *source); /* 0x01558b50 */
void context_copy_14(void *destination, const void *source); /* 0x01558b80 */
void context_copy_48(void *destination, const void *source); /* 0x01558b94 */
void af_unit_record_copy(void *dst, const void *src); /* 0x01558bc0 */
void af_area_block_copy(void *dst, const void *src); /* 0x01558be4 */
void af_request_block_copy(void *dst, const void *src); /* 0x01558bfc */
void profile_copy_block2e8(uint8_t *destination, const uint8_t *source); /* 0x01558c18 */
void profile_copy_block534(uint8_t *destination, const uint8_t *source); /* 0x01558c4c */
void context_copy_80(void *destination, const void *source); /* 0x01558c94 */
void af_context_write_qword(void *destination, uint64_t value); /* 0x01558d14 */
uint32_t field_word_c4(const uint8_t *base); /* 0x01558d4c */
void af_ctx_store_lens_check(uint8_t *record, uint32_t value); /* 0x01558d54 */
uint32_t field_word_c8(const uint8_t *base); /* 0x01558d70 */
void af_ctx_store_mode_a(uint8_t *record, uint32_t value); /* 0x01558d78 */
uint16_t field_half_b8(const uint8_t *base); /* 0x01558d94 */
void af_ctx_store_mode_b(uint8_t *record, uint16_t value); /* 0x01558d9c */
uint32_t af_ctx_load_sensor_mode(const uint8_t *record); /* 0x01558dbc */
void af_ctx_store_sensor_mode(uint8_t *record, uint32_t value); /* 0x01558dc4 */
uint8_t field_byte_d4(const uint8_t *base); /* 0x01558de0 */
void af_ctx_store_byte_d4(uint8_t *record, uint8_t value); /* 0x01558de8 */
uint16_t af_ctx_load_half_ae(const uint8_t *record); /* 0x01558e04 */
void af_ctx_store_half_ae(uint8_t *record, uint16_t value); /* 0x01558e0c */
uint16_t af_ctx_load_half_8c(const uint8_t *record); /* 0x01558e28 */
void af_ctx_store_half_8c(uint8_t *record, uint16_t value); /* 0x01558e30 */
uint32_t field_word_204(const uint8_t *base); /* 0x01558e4c */
void af_ctx_store_word_204(uint8_t *record, uint32_t value); /* 0x01558e54 */
uint32_t field_word_208(const uint8_t *base); /* 0x01558e70 */
void af_ctx_store_word_208(uint8_t *record, uint32_t value); /* 0x01558e78 */
uint32_t field_word_d8(const uint8_t *base); /* 0x01558e94 */
void af_ctx_store_word_d8(uint8_t *record, uint32_t value); /* 0x01558e9c */
uint32_t field_word_0(const uint8_t *base); /* 0x01558eb8 */
void af_ctx_store_frame_format(uint8_t *record, const uint32_t *value); /* 0x01558ec0 */
uint32_t field_word_dc(const uint8_t *base); /* 0x01558ee0 */
void af_ctx_store_word_dc(uint8_t *record, uint32_t value); /* 0x01558ee8 */
uint32_t field_word_e0(const uint8_t *base); /* 0x01558f04 */
void af_ctx_store_word_e0(uint8_t *record, uint32_t value); /* 0x01558f0c */
uint32_t field_word_e4(const uint8_t *base); /* 0x01558f28 */
void af_ctx_store_word_e4(uint8_t *record, uint32_t value); /* 0x01558f30 */
uint32_t field_word_e8(const uint8_t *base); /* 0x01558f4c */
void af_ctx_store_word_e8(uint8_t *record, uint32_t value); /* 0x01558f54 */
uint32_t field_word_ec(const uint8_t *base); /* 0x01558f70 */
void af_ctx_store_word_ec(uint8_t *record, uint32_t value); /* 0x01558f78 */
uint32_t field_word_f0(const uint8_t *base); /* 0x01558f94 */
void af_ctx_store_word_f0(uint8_t *record, uint32_t value); /* 0x01558f9c */
uint32_t field_word_f4(const uint8_t *base); /* 0x01558fb8 */
void af_ctx_store_word_f4(uint8_t *record, uint32_t value); /* 0x01558fc0 */
uint32_t field_word_f8(const uint8_t *base); /* 0x01558fdc */
void af_ctx_store_word_f8(uint8_t *record, uint32_t value); /* 0x01558fe4 */
uint32_t field_word_fc(const uint8_t *base); /* 0x01559000 */
void af_ctx_store_word_fc(uint8_t *record, uint32_t value); /* 0x01559008 */
uint32_t field_word_274(const uint8_t *base); /* 0x01559024 */
void af_ctx_store_word_274(uint8_t *record, uint32_t value); /* 0x0155902c */
uint32_t field_word_100(const uint8_t *base); /* 0x0155904c */
void af_ctx_store_word_100(uint8_t *record, uint32_t value); /* 0x01559054 */
uint32_t af_ctx_load_word_20c(const uint8_t *record); /* 0x01559074 */
void af_ctx_store_word_20c(uint8_t *record, uint32_t value); /* 0x0155907c */
uint32_t field_word_108(const uint8_t *base); /* 0x01559098 */
void af_ctx_store_word_108(uint8_t *record, uint32_t value); /* 0x015590a0 */
uint32_t field_word_120(const uint8_t *base); /* 0x015590c0 */
void af_ctx_store_word_120(uint8_t *record, uint32_t value); /* 0x015590c8 */
uint16_t field_half_8e(const uint8_t *base); /* 0x015590e4 */
void af_ctx_store_half_8e(uint8_t *record, uint16_t value); /* 0x015590ec */
uint32_t af_ctx_load_word_88(const uint8_t *record); /* 0x01559108 */
void af_ctx_store_word_88(uint8_t *record, uint32_t value); /* 0x01559110 */
uint16_t field_half_90(const uint8_t *base); /* 0x0155912c */
void af_ctx_store_half_90(uint8_t *record, uint16_t value); /* 0x01559134 */
uint16_t field_half_94(const uint8_t *base); /* 0x01559150 */
void af_ctx_store_half_94(uint8_t *record, uint16_t value); /* 0x01559158 */
uint32_t af_ctx_load_frame_aperture_mode(const uint8_t *record); /* 0x01559178 */
void af_ctx_store_frame_aperture_mode(uint8_t *record, uint32_t value); /* 0x01559180 */
uint16_t field_half_92(const uint8_t *base); /* 0x015591a0 */
void af_ctx_store_half_92(uint8_t *record, uint16_t value); /* 0x015591a8 */
uint32_t field_word_124(const uint8_t *base); /* 0x015591c8 */
void af_ctx_store_word_124(uint8_t *record, uint32_t value); /* 0x015591d0 */
uint16_t af_ctx_record_half_96(const uint8_t *base); /* 0x015591ec */
void af_ctx_store_half_96(uint8_t *record, uint16_t value); /* 0x015591f4 */
uint16_t field_half_98(const uint8_t *base); /* 0x01559210 */
void af_ctx_store_half_98(uint8_t *record, uint16_t value); /* 0x01559218 */
uint16_t field_half_9a(const uint8_t *base); /* 0x01559234 */
void af_ctx_store_half_9a(uint8_t *record, uint16_t value); /* 0x0155923c */
uint32_t af_ctx_load_word_12c(const uint8_t *record); /* 0x01559258 */
void af_ctx_store_word_12c(uint8_t *record, uint32_t value); /* 0x01559260 */
uint32_t field_word_130(const uint8_t *base); /* 0x01559268 */
void af_ctx_store_frame_kind(uint8_t *record, uint32_t value); /* 0x01559270 */
uint64_t field_qword_c(const uint8_t *base); /* 0x0155928c */
void af_ctx_store_qword_0c(uint8_t *record, const uint64_t *value); /* 0x01559294 */
uint64_t field_qword_2c(const uint8_t *base); /* 0x015592b4 */
void af_ctx_store_frame_size_pair(uint8_t *record, const uint64_t *value); /* 0x015592bc */
uint32_t field_word_210(const uint8_t *base); /* 0x015592e0 */
void af_ctx_store_word_210(uint8_t *record, uint32_t value); /* 0x015592e8 */
uint32_t af_ctx_load_word_214(const uint8_t *record); /* 0x01559304 */
void af_ctx_store_word_214(uint8_t *record, uint32_t value); /* 0x0155930c */
uint16_t field_half_b0(const uint8_t *base); /* 0x01559328 */
void af_ctx_store_scale_percent(uint8_t *record, uint16_t value); /* 0x01559330 */
uint32_t field_word_134(const uint8_t *base); /* 0x0155934c */
void af_ctx_store_word_134(uint8_t *record, uint32_t value); /* 0x01559354 */
uint32_t field_word_138(const uint8_t *base); /* 0x01559370 */
void af_ctx_store_word_138(uint8_t *record, uint32_t value); /* 0x01559378 */
uint32_t field_word_13c(const uint8_t *base); /* 0x01559394 */
void af_ctx_store_word_13c(uint8_t *record, uint32_t value); /* 0x0155939c */
uint64_t field_u16x3_1c(const uint8_t *base); /* 0x015593b8 */
void af_ctx_store_u16x3_1c(uint8_t *record, const uint16_t value[3]); /* 0x015593dc */
uint64_t af_ctx_load_qword_24(const uint8_t *record); /* 0x01559404 */
void af_ctx_store_qword_24(uint8_t *record, const uint64_t *value); /* 0x0155940c */
uint64_t af_ctx_load_qword_14(const uint8_t *record); /* 0x0155942c */
void af_ctx_store_qword_14(uint8_t *record, const uint64_t *value); /* 0x01559434 */
uint16_t af_ctx_load_half_b2(const uint8_t *record); /* 0x01559458 */
void af_ctx_store_half_b2(uint8_t *record, uint16_t value); /* 0x01559460 */
uint16_t field_half_b4(const uint8_t *base); /* 0x01559480 */
void af_ctx_store_half_b4(uint8_t *record, uint16_t value); /* 0x01559488 */
uint32_t field_word_128(const uint8_t *base); /* 0x015594a4 */
void af_ctx_store_word_128(uint8_t *record, uint32_t value); /* 0x015594ac */
uint32_t field_word_140(const uint8_t *base); /* 0x015594c8 */
void af_ctx_store_word_140(uint8_t *record, uint32_t value); /* 0x015594d0 */
uint32_t af_ctx_load_word_144(const uint8_t *record); /* 0x015594ec */
void af_ctx_store_word_144(uint8_t *record, uint32_t value); /* 0x015594f4 */
uint32_t af_ctx_load_word_148(const uint8_t *record); /* 0x01559510 */
void af_ctx_store_word_148(uint8_t *record, uint32_t value); /* 0x01559518 */
uint32_t field_word_14c(const uint8_t *base); /* 0x01559534 */
void af_ctx_store_word_14c(uint8_t *record, uint32_t value); /* 0x0155953c */
uint32_t field_word_21c(const uint8_t *base); /* 0x01559558 */
void af_ctx_store_word_21c(uint8_t *record, uint32_t value); /* 0x01559560 */
uint32_t af_ctx_load_word_218(const uint8_t *record); /* 0x0155957c */
void af_ctx_store_word_218(uint8_t *record, uint32_t value); /* 0x01559584 */
uint32_t af_ctx_load_word_234(const uint8_t *record); /* 0x015595a0 */
void af_ctx_store_word_234(uint8_t *record, uint32_t value); /* 0x015595a8 */
uint32_t af_ctx_load_word_224(const uint8_t *record); /* 0x015595c4 */
void af_ctx_store_word_224(uint8_t *record, uint32_t value); /* 0x015595cc */
uint32_t field_word_150(const uint8_t *base); /* 0x015595e8 */
void af_ctx_store_unit_state(uint8_t *record, uint32_t value); /* 0x015595f0 */
uint32_t field_word_154(const uint8_t *base); /* 0x0155960c */
void af_ctx_store_word_154(uint8_t *record, uint32_t value); /* 0x01559614 */
uint32_t af_ctx_load_word_15c(const uint8_t *record); /* 0x01559630 */
void af_ctx_store_word_15c(uint8_t *record, uint32_t value); /* 0x01559638 */
uint32_t af_ctx_load_word_158(const uint8_t *record); /* 0x01559654 */
void af_ctx_store_word_158(uint8_t *record, uint32_t value); /* 0x0155965c */
uint32_t af_ctx_load_word_160(const uint8_t *record); /* 0x01559678 */
void af_ctx_store_word_160(uint8_t *record, uint32_t value); /* 0x01559680 */
uint32_t field_word_220(const uint8_t *base); /* 0x0155969c */
void af_ctx_store_word_220(uint8_t *record, uint32_t value); /* 0x015596a4 */
uint32_t field_word_228(const uint8_t *base); /* 0x015596c0 */
void af_ctx_store_word_228(uint8_t *record, uint32_t value); /* 0x015596c8 */
uint32_t af_ctx_load_word_238(const uint8_t *record); /* 0x015596e4 */
void af_ctx_store_word_238(uint8_t *record, uint32_t value); /* 0x015596ec */
uint32_t af_ctx_load_word_22c(const uint8_t *record); /* 0x01559708 */
void af_ctx_store_word_22c(uint8_t *record, uint32_t value); /* 0x01559710 */
uint32_t field_word_230(const uint8_t *base); /* 0x01559730 */
void af_ctx_store_word_230(uint8_t *record, uint32_t value); /* 0x01559738 */
uint16_t field_half_b6(const uint8_t *base); /* 0x01559758 */
void af_ctx_store_half_b6(uint8_t *record, uint16_t value); /* 0x01559760 */
uint32_t af_ctx_load_word_23c(const uint8_t *record); /* 0x01559780 */
void af_ctx_store_word_23c(uint8_t *record, uint32_t value); /* 0x01559788 */
uint32_t field_word_240(const uint8_t *base); /* 0x015597a8 */
void af_ctx_store_word_240(uint8_t *record, uint32_t value); /* 0x015597b0 */
uint16_t af_ctx_position_00_load(const uint8_t *base); /* 0x015597d0 */
void af_ctx_position_00_set_load(uint8_t *base, uint16_t value); /* 0x015597d8 */
uint16_t af_ctx_position_02_load(const uint8_t *base); /* 0x015597e0 */
void af_ctx_position_02_set_load(uint8_t *base, uint16_t value); /* 0x015597e8 */
uint16_t af_ctx_position_04_load(const uint8_t *base); /* 0x015597f0 */
void af_ctx_position_04_set_load(uint8_t *base, uint16_t value); /* 0x015597f8 */
uint16_t af_ctx_position_06_load(const uint8_t *base); /* 0x01559800 */
void af_ctx_position_06_set_load(uint8_t *base, uint16_t value); /* 0x01559808 */
uint16_t af_ctx_position_08_load(const uint8_t *base); /* 0x01559810 */
void af_ctx_position_08_set_load(uint8_t *base, uint16_t value); /* 0x01559818 */
uint16_t af_ctx_position_0a_load(const uint8_t *base); /* 0x01559820 */
void af_ctx_position_0a_set_load(uint8_t *base, uint16_t value); /* 0x01559828 */
uint16_t af_ctx_position_0c_load(const uint8_t *base); /* 0x01559830 */
void af_ctx_position_0c_set_load(uint8_t *base, uint16_t value); /* 0x01559838 */
uint16_t af_ctx_position_0e_load(const uint8_t *base); /* 0x01559840 */
void af_ctx_position_0e_set_load(uint8_t *base, uint16_t value); /* 0x01559848 */
void af_ctx_position_10_set_load(uint8_t *base, uint16_t value); /* 0x01559858 */
uint16_t af_ctx_position_12_load(const uint8_t *base); /* 0x01559860 */
void af_ctx_position_12_set_load(uint8_t *base, uint16_t value); /* 0x01559868 */
uint16_t af_ctx_position_14_load(const uint8_t *base); /* 0x01559870 */
void af_ctx_position_14_set_load(uint8_t *base, uint16_t value); /* 0x01559878 */
uint16_t af_ctx_position_16_load(const uint8_t *base); /* 0x01559880 */
void af_ctx_position_16_set_load(uint8_t *base, uint16_t value); /* 0x01559888 */
uint16_t af_ctx_position_18_load(const uint8_t *base); /* 0x01559890 */
void af_ctx_position_18_set_load(uint8_t *base, uint16_t value); /* 0x01559898 */
uint16_t af_ctx_position_1a_load(const uint8_t *base); /* 0x015598a0 */
void af_ctx_position_1a_set_load(uint8_t *base, uint16_t value); /* 0x015598a8 */
uint16_t af_ctx_position_1c_load(const uint8_t *base); /* 0x015598b0 */
void af_ctx_position_1c_set_load(uint8_t *base, uint16_t value); /* 0x015598b8 */
uint16_t af_ctx_position_1e_load(const uint8_t *base); /* 0x015598c0 */
void af_ctx_position_1e_set_load(uint8_t *base, uint16_t value); /* 0x015598c8 */
void af_ctx_position_20_set_load(uint8_t *base, uint16_t value); /* 0x015598d8 */
uint16_t af_ctx_position_22_load(const uint8_t *base); /* 0x015598e0 */
void af_ctx_position_22_set_load(uint8_t *base, uint16_t value); /* 0x015598e8 */
uint16_t af_ctx_position_24_load(const uint8_t *base); /* 0x015598f0 */
void af_ctx_position_24_set_load(uint8_t *base, uint16_t value); /* 0x015598f8 */
uint16_t af_ctx_position_26_load(const uint8_t *base); /* 0x01559900 */
void af_ctx_position_26_set_load(uint8_t *base, uint16_t value); /* 0x01559908 */
uint16_t af_ctx_position_28_load(const uint8_t *base); /* 0x01559910 */
void af_ctx_position_28_set_load(uint8_t *base, uint16_t value); /* 0x01559918 */
uint16_t af_ctx_position_2a_load(const uint8_t *base); /* 0x01559920 */
void af_ctx_position_2a_set_load(uint8_t *base, uint16_t value); /* 0x01559928 */
uint16_t af_ctx_position_2c_load(const uint8_t *base); /* 0x01559930 */
void af_ctx_position_2c_set_load(uint8_t *base, uint16_t value); /* 0x01559938 */
uint32_t af_ctx_lens_row_index_load(const uint8_t *base); /* 0x01559940 */
void af_ctx_position_30_set_load(uint8_t *base, uint32_t value); /* 0x01559948 */
uint32_t af_ctx_lens_block_word_34_load(const uint8_t *base); /* 0x01559950 */
void af_ctx_position_34_set_load(uint8_t *base, uint32_t value); /* 0x01559958 */
uint32_t af_ctx_lens_block_word_38_load(const uint8_t *base); /* 0x01559960 */
void af_ctx_position_38_set_load(uint8_t *base, uint32_t value); /* 0x01559968 */
uint32_t af_ctx_lens_block_word_3c_load(const uint8_t *base); /* 0x01559970 */
void af_ctx_position_3c_set_load(uint8_t *base, uint32_t value); /* 0x01559978 */
uint32_t field_word_0_2(const uint8_t *base); /* 0x01559980 */
void field_store_0(uint8_t *base, uint32_t value); /* 0x01559988 */
void af_ctx_request_index_set_load(uint8_t *base, uint32_t value); /* 0x01559998 */
struct af_context_pair field_pair_8(const uint8_t *base); /* 0x015599a0 */
void field_copy16_8(uint8_t *base, const void *src); /* 0x015599a8 */
struct af_context_pair af_ctx_request_pair_18_load(const uint8_t *base); /* 0x015599b4 */
void af_ctx_value_copy_set_load(uint8_t *base, const void *src); /* 0x015599bc */
uint32_t af_ctx_word_3c_load(const uint8_t *base); /* 0x015599c8 */
void af_ctx_value_3c_set_load(uint8_t *base, uint32_t value); /* 0x015599d0 */
uint32_t af_ctx_section3_word_1c_load(const uint8_t *base); /* 0x01559a74 */
uint64_t af_ctx_section3_qword_38_load(const uint8_t *base); /* 0x01559a84 */
uint8_t af_ctx_section3_byte_40_load(const uint8_t *base); /* 0x01559a98 */
uint8_t af_ctx_section3_byte_41_load(const uint8_t *base); /* 0x01559aa8 */
uint8_t af_ctx_section3_byte_45_load(const uint8_t *base); /* 0x01559ad0 */
uint16_t af_ctx_section3_half_46_load(const uint8_t *base); /* 0x01559ae0 */
uint16_t af_ctx_section3_half_48_load(const uint8_t *base); /* 0x01559af0 */
uint32_t field_word_0_3(const uint8_t *base); /* 0x01559b00 */
uint32_t field_word_4(const uint8_t *base); /* 0x01559b10 */
uint32_t field_word_8(const uint8_t *base); /* 0x01559b20 */
uint32_t field_word_8_3(const uint8_t *base); /* 0x01559b50 */
void af_ctx_area_word_08_store(uint8_t *base, uint32_t value); /* 0x01559b58 */
uint32_t af_ctx_area_word_0c_load(const uint8_t *base); /* 0x01559b60 */
void af_ctx_area_word_0c_store(uint8_t *base, uint32_t value); /* 0x01559b68 */
uint16_t field_half_10(const uint8_t *base); /* 0x01559b70 */
uint16_t record_get_halfword_12(const void *record); /* 0x01559b80 */
uint16_t af_ctx_area_half_38_load(const uint8_t *base); /* 0x01559b90 */
void af_ctx_area_half_38_store(uint8_t *base, uint16_t value); /* 0x01559b98 */
uint16_t af_ctx_area_u16_36_load(const uint8_t *base); /* 0x01559ba0 */
void af_ctx_area_half_36_store(uint8_t *base, uint16_t value); /* 0x01559ba8 */
uint16_t af_ctx_area_half_14_load(const uint8_t *base); /* 0x01559bb0 */
uint16_t af_ctx_area_half_16_load(const uint8_t *base); /* 0x01559bc0 */
uint16_t field_half_32(const uint8_t *base); /* 0x01559bd0 */
void af_ctx_area_half_32_store(uint8_t *base, uint16_t value); /* 0x01559bd8 */
uint16_t field_half_34(const uint8_t *base); /* 0x01559be0 */
void af_ctx_area_half_34_store(uint8_t *base, uint16_t value); /* 0x01559be8 */
uint16_t af_ctx_area_half_18_load(const uint8_t *base); /* 0x01559bf0 */
uint16_t af_ctx_area_half_1c_load(const uint8_t *base); /* 0x01559c10 */
uint16_t field_half_20(const uint8_t *base); /* 0x01559c20 */
uint16_t af_ctx_area_half_1e_load(const uint8_t *base); /* 0x01559c30 */
uint32_t field_word_2c(const uint8_t *base); /* 0x01559c40 */
void af_area_write_u32_2c(uint8_t *entry, uint32_t value); /* 0x01559c48 */
uint8_t af_area_read_u8_30(const uint8_t *entry); /* 0x01559c50 */
uint32_t af_area_read_u32_24(const uint8_t *entry); /* 0x01559c60 */
void af_area_write_u32_24(uint8_t *entry, uint32_t value); /* 0x01559c68 */
uint32_t af_area_read_u32_58(const uint8_t *entry); /* 0x01559d10 */
void af_area_write_u32_58(uint8_t *entry, uint32_t value); /* 0x01559d18 */
uint32_t af_area_read_u32_5c(const uint8_t *entry); /* 0x01559d20 */
void af_area_write_u32_5c(uint8_t *entry, uint32_t value); /* 0x01559d28 */
uint32_t af_area_read_u32_60(const uint8_t *entry); /* 0x01559d30 */
void af_area_write_u32_60(uint8_t *entry, uint32_t value); /* 0x01559d38 */
uint32_t af_area_read_u32_64(const uint8_t *entry); /* 0x01559d40 */
void af_area_write_u32_64(uint8_t *entry, uint32_t value); /* 0x01559d48 */
uint32_t af_area_read_u32_68(const uint8_t *entry); /* 0x01559d50 */
void af_area_write_u32_68(uint8_t *entry, uint32_t value); /* 0x01559d58 */
uint64_t af_area_read_u64_90(const uint8_t *entry); /* 0x01559d70 */
uint32_t af_area_read_u32_98(const uint8_t *entry); /* 0x01559d80 */
void af_area_write_u32_98(uint8_t *entry, uint32_t value); /* 0x01559d88 */
uint16_t af_area_read_u16_a0(const uint8_t *entry); /* 0x01559d90 */
uint16_t af_area_read_u16_a2(const uint8_t *entry); /* 0x01559da0 */
uint32_t af_area_read_u32_a8(const uint8_t *entry); /* 0x01559de0 */
uint32_t af_area_read_u32_ac(const uint8_t *entry); /* 0x01559df0 */
uint32_t af_area_read_u32_b0(const uint8_t *entry); /* 0x01559e00 */
uint32_t af_area_read_u32_b4(const uint8_t *entry); /* 0x01559e10 */
uint32_t af_area_read_u32_b8(const uint8_t *entry); /* 0x01559e20 */
uint32_t af_area_read_u32_bc(const uint8_t *entry); /* 0x01559e30 */
void af_area_write_u16_44(uint8_t *entry, uint16_t value); /* 0x01559e78 */
uint32_t field_word_0_4(const uint8_t *base); /* 0x01559fe0 */
uint32_t field_word_8_2(const uint8_t *base); /* 0x01559ff0 */
struct af_context_pair field_pair_c(const uint8_t *base); /* 0x0155a000 */
uint32_t field_word_28(const uint8_t *base); /* 0x0155a04c */
struct af_context_pair af_ctx_query_pair_30_load(const uint8_t *base); /* 0x0155a05c */
struct af_context_pair af_area_read_pair_6c(const uint8_t *entry); /* 0x0155a0ec */
struct af_context_pair af_area_read_pair_7c(const uint8_t *entry); /* 0x0155a108 */
uint16_t af_ctx_load_half_bc(const uint8_t *record); /* 0x0155a2cc */
void af_ctx_store_half_bc(uint8_t *record, uint16_t value); /* 0x0155a2d4 */
uint16_t af_ctx_load_half_be(const uint8_t *record); /* 0x0155a2f4 */
void af_ctx_store_half_be(uint8_t *record, uint16_t value); /* 0x0155a2fc */
uint32_t field_word_1cc(const uint8_t *base); /* 0x0155a31c */
void af_ctx_store_word_1cc(uint8_t *record, uint32_t value); /* 0x0155a324 */
uint16_t af_ctx_load_half_c0(const uint8_t *record); /* 0x0155a344 */
void af_ctx_store_half_c0(uint8_t *record, uint16_t value); /* 0x0155a34c */
uint32_t field_word_164(const uint8_t *base); /* 0x0155a4e4 */
void af_ctx_store_word_164(uint8_t *record, uint32_t value); /* 0x0155a4ec */
uint32_t field_word_168(const uint8_t *base); /* 0x0155a50c */
void af_ctx_store_word_168(uint8_t *record, uint32_t value); /* 0x0155a514 */
void af_ctx_load_block_2c9(const uint8_t *record, void *out); /* 0x0155a534 */
void af_ctx_store_block_2c9(uint8_t *record, const void *value); /* 0x0155a558 */
void af_ctx_load_block_2cd(const uint8_t *record, void *out); /* 0x0155a590 */
void af_ctx_store_block_2cd(uint8_t *record, const void *value); /* 0x0155a5b4 */
uint8_t af_ctx_load_byte_2c8(const uint8_t *record); /* 0x0155a5ec */
void af_ctx_store_byte_2c8(uint8_t *record, uint8_t value); /* 0x0155a5f4 */
uint8_t field_byte_2c1(const uint8_t *base); /* 0x0155a614 */
void af_ctx_store_byte_2c1(uint8_t *record, uint8_t value); /* 0x0155a61c */
uint32_t af_ctx_load_word_178(const uint8_t *record); /* 0x0155a63c */
void af_ctx_store_word_178(uint8_t *record, uint32_t value); /* 0x0155a644 */
uint32_t field_word_244(const uint8_t *base); /* 0x0155a664 */
void af_ctx_store_word_244(uint8_t *record, uint32_t value); /* 0x0155a66c */
uint32_t af_ctx_load_word_16c(const uint8_t *record); /* 0x0155a68c */
void af_ctx_store_word_16c(uint8_t *record, uint32_t value); /* 0x0155a694 */
uint32_t field_word_170(const uint8_t *base); /* 0x0155a6b4 */
void af_ctx_store_word_170(uint8_t *record, uint32_t value); /* 0x0155a6bc */
uint32_t field_word_248(const uint8_t *base); /* 0x0155a6dc */
void af_ctx_store_word_248(uint8_t *record, uint32_t value); /* 0x0155a6e4 */
uint32_t field_word_24c(const uint8_t *base); /* 0x0155a704 */
void af_ctx_store_word_24c(uint8_t *record, uint32_t value); /* 0x0155a70c */
uint32_t field_word_17c(const uint8_t *base); /* 0x0155a730 */
void af_ctx_store_word_17c(uint8_t *record, uint32_t value); /* 0x0155a738 */
uint32_t field_word_174(const uint8_t *base); /* 0x0155a758 */
void af_ctx_store_word_174(uint8_t *record, uint32_t value); /* 0x0155a760 */
uint32_t field_word_250(const uint8_t *base); /* 0x0155a780 */
void af_ctx_store_word_250(uint8_t *record, uint32_t value); /* 0x0155a788 */
uint32_t field_word_254(const uint8_t *base); /* 0x0155a7a8 */
void af_ctx_store_word_254(uint8_t *record, uint32_t value); /* 0x0155a7b0 */
uint32_t field_word_258(const uint8_t *base); /* 0x0155a7d0 */
void af_ctx_store_word_258(uint8_t *record, uint32_t value); /* 0x0155a7d8 */
uint32_t field_word_180(const uint8_t *base); /* 0x0155a7f8 */
void af_ctx_store_word_180(uint8_t *record, uint32_t value); /* 0x0155a800 */
uint32_t field_word_25c(const uint8_t *base); /* 0x0155a820 */
void af_ctx_store_word_25c(uint8_t *record, uint32_t value); /* 0x0155a828 */
uint32_t af_ctx_load_word_188(const uint8_t *record); /* 0x0155a848 */
void af_ctx_store_word_188(uint8_t *record, uint32_t value); /* 0x0155a850 */
uint32_t field_word_18c(const uint8_t *base); /* 0x0155a874 */
void af_ctx_store_word_18c(uint8_t *record, uint32_t value); /* 0x0155a87c */
uint32_t field_word_190(const uint8_t *base); /* 0x0155a898 */
void af_ctx_store_word_190(uint8_t *record, uint32_t value); /* 0x0155a8a0 */
uint8_t field_byte_2d1(const uint8_t *base); /* 0x0155a8c0 */
void af_ctx_store_byte_2d1(uint8_t *record, uint8_t value); /* 0x0155a8c8 */
uint8_t field_byte_2d2(const uint8_t *base); /* 0x0155a8e8 */
void af_ctx_store_byte_2d2(uint8_t *record, uint8_t value); /* 0x0155a8f0 */
uint32_t field_word_2d4(const uint8_t *base); /* 0x0155a910 */
void af_ctx_store_word_2d4(uint8_t *record, uint32_t value); /* 0x0155a918 */
uint8_t field_byte_2d8(const uint8_t *base); /* 0x0155a938 */
void af_ctx_store_byte_2d8(uint8_t *record, uint8_t value); /* 0x0155a940 */
uint32_t field_word_260(const uint8_t *base); /* 0x0155a960 */
void af_ctx_store_word_260(uint8_t *record, uint32_t value); /* 0x0155a968 */
uint32_t field_word_264(const uint8_t *base); /* 0x0155a988 */
void af_ctx_store_word_264(uint8_t *record, uint32_t value); /* 0x0155a990 */
uint32_t field_word_194(const uint8_t *base); /* 0x0155a9b0 */
void af_ctx_store_word_194(uint8_t *record, uint32_t value); /* 0x0155a9b8 */
uint32_t field_word_198(const uint8_t *base); /* 0x0155a9d8 */
void af_ctx_store_word_198(uint8_t *record, uint32_t value); /* 0x0155a9e0 */
uint32_t field_word_19c(const uint8_t *base); /* 0x0155aa00 */
void af_ctx_store_word_19c(uint8_t *record, uint32_t value); /* 0x0155aa08 */
void af_ctx_cells_copy(const uint8_t *record, void *out); /* 0x0155aa24 */
void af_ctx_store_block_34(uint8_t *record, const void *value); /* 0x0155aa48 */
uint32_t af_ctx_load_word_10c(const uint8_t *record); /* 0x0155aa80 */
void af_ctx_store_word_10c(uint8_t *record, uint32_t value); /* 0x0155aa88 */
uint32_t field_word_110(const uint8_t *base); /* 0x0155aaa8 */
void af_ctx_store_word_110(uint8_t *record, uint32_t value); /* 0x0155aab0 */
uint32_t af_ctx_load_word_114(const uint8_t *record); /* 0x0155aad0 */
void af_ctx_store_word_114(uint8_t *record, uint32_t value); /* 0x0155aad8 */
uint32_t af_ctx_load_word_118(const uint8_t *record); /* 0x0155aaf8 */
void af_ctx_store_word_118(uint8_t *record, uint32_t value); /* 0x0155ab00 */
uint32_t af_ctx_load_word_11c(const uint8_t *record); /* 0x0155ab20 */
void af_ctx_store_word_11c(uint8_t *record, uint32_t value); /* 0x0155ab28 */
uint16_t af_ctx_load_half_ba(const uint8_t *record); /* 0x0155ab48 */
void af_ctx_store_half_ba(uint8_t *record, uint16_t value); /* 0x0155ab50 */
uint8_t af_ctx_load_byte_2c2(const uint8_t *record); /* 0x0155ab70 */
void af_ctx_store_byte_2c2(uint8_t *record, uint8_t value); /* 0x0155ab78 */
uint32_t af_ctx_load_word_7c(const uint8_t *record); /* 0x0155ab98 */
void af_ctx_store_word_7c(uint8_t *record, const uint32_t *value); /* 0x0155aba0 */
uint8_t af_ctx_load_byte_2c3(const uint8_t *record); /* 0x0155abc0 */
void af_ctx_store_byte_2c3(uint8_t *record, uint8_t value); /* 0x0155abc8 */
uint8_t af_ctx_load_word_268(const uint8_t *record); /* 0x0155abe4 */
void af_ctx_store_word_268(uint8_t *record, uint32_t value); /* 0x0155abec */
uint8_t field_byte_26c(const uint8_t *base); /* 0x0155ac0c */
void af_ctx_store_word_26c(uint8_t *record, uint32_t value); /* 0x0155ac14 */
uint32_t af_ctx_load_word_270(const uint8_t *record); /* 0x0155ac34 */
uint32_t af_ctx_cell_value_read(const uint8_t *record); /* 0x0155ac58 */
void af_ctx_cell_value_write(uint8_t *record, uint32_t value); /* 0x0155ac88 */
_Bool af_ctx_cells_scan_state_1_or_2(const uint8_t *record); /* 0x0155acbc */
void af_ctx_cell_state_write_1(uint8_t *record); /* 0x0155ad1c */
uint32_t af_ctx_cell_state_read(const uint8_t *record); /* 0x0155ad50 */
void af_ctx_cell_state_write(uint8_t *record, uint32_t value); /* 0x0155ad80 */
uint16_t af_ctx_cell_half_8_read(const uint8_t *record); /* 0x0155adb4 */
void af_ctx_cell_half_8_write(uint8_t *record, uint16_t value); /* 0x0155ade4 */
_Bool af_ctx_cell_state_is_5(const uint8_t *record); /* 0x0155ae18 */
void af_ctx_cell_state_write_5_if_1(uint8_t *record, uint32_t flag); /* 0x0155ae34 */
void af_ctx_selected_cell_copy_out(const uint8_t *record, void *out); /* 0x0155ae74 */
void af_ctx_selected_cell_replace_in_snapshot(uint8_t *record, const void *src); /* 0x0155aecc */
void af_ctx_record_mark_word_10c_rise(uint8_t *record, uint32_t value); /* 0x0155af24 */
void af_ctx_store_word_270(uint8_t *record, uint32_t value); /* 0x0155af58 */
uint32_t field_word_d0(const uint8_t *base); /* 0x0155af74 */
void af_ctx_store_word_d0(uint8_t *record, uint32_t value); /* 0x0155af7c */
void af_ctx_record_slot_table_copy(const uint8_t *record, int16_t table[9]); /* 0x0155af98 */
void af_ctx_store_block_9c(uint8_t *record, const void *value); /* 0x0155afbc */
uint8_t field_byte_d5(const uint8_t *base); /* 0x0155aff0 */
void af_ctx_store_byte_d5(uint8_t *record, uint8_t value); /* 0x0155aff8 */
uint32_t field_word_1a0(const uint8_t *base); /* 0x0155b014 */
void af_ctx_store_word_1a0(uint8_t *record, uint32_t value); /* 0x0155b01c */
uint8_t af_ctx_load_byte_d6(const uint8_t *record); /* 0x0155b03c */
void af_ctx_store_byte_d6(uint8_t *record, uint8_t value); /* 0x0155b044 */
uint32_t af_ctx_record_word_2c4(const uint8_t *base); /* 0x0155b064 */
void af_ctx_store_word_2c4(uint8_t *record, uint32_t value); /* 0x0155b06c */
uint32_t field_word_1a4(const uint8_t *base); /* 0x0155b088 */
void af_ctx_store_word_1a4(uint8_t *record, uint32_t value); /* 0x0155b090 */
uint32_t af_ctx_load_word_278(const uint8_t *record); /* 0x0155b0b4 */
void af_ctx_store_word_278(uint8_t *record, uint32_t value); /* 0x0155b0bc */
uint32_t field_word_1c0(const uint8_t *base); /* 0x0155b0e0 */
void af_ctx_store_word_1c0(uint8_t *record, uint32_t value); /* 0x0155b0e8 */
uint32_t field_word_1c4(const uint8_t *base); /* 0x0155b108 */
void af_ctx_store_word_1c4(uint8_t *record, uint32_t value); /* 0x0155b110 */
uint32_t field_word_2b0(const uint8_t *base); /* 0x0155b130 */
void af_ctx_store_word_2b0(uint8_t *record, uint32_t value); /* 0x0155b138 */
uint32_t field_word_2b4(const uint8_t *base); /* 0x0155b154 */
void af_ctx_store_word_2b4(uint8_t *record, uint32_t value); /* 0x0155b15c */
uint32_t af_ctx_load_word_1a8(const uint8_t *record); /* 0x0155b178 */
void af_ctx_store_word_1a8(uint8_t *record, uint32_t value); /* 0x0155b180 */
uint32_t field_word_1ac(const uint8_t *base); /* 0x0155b1a4 */
void af_ctx_store_word_1ac(uint8_t *record, uint32_t value); /* 0x0155b1ac */
uint32_t field_word_27c(const uint8_t *base); /* 0x0155b1d0 */
void af_ctx_store_word_27c(uint8_t *record, uint32_t value); /* 0x0155b1d8 */
uint32_t field_word_1b0(const uint8_t *base); /* 0x0155b1f8 */
void af_ctx_store_word_1b0(uint8_t *record, uint32_t value); /* 0x0155b200 */
uint32_t field_word_1b4(const uint8_t *base); /* 0x0155b220 */
void af_ctx_store_word_1b4(uint8_t *record, uint32_t value); /* 0x0155b228 */
uint32_t field_word_1b8(const uint8_t *base); /* 0x0155b248 */
void af_ctx_store_word_1b8(uint8_t *record, uint32_t value); /* 0x0155b250 */
uint32_t field_word_1bc(const uint8_t *base); /* 0x0155b270 */
void af_ctx_store_word_1bc(uint8_t *record, uint32_t value); /* 0x0155b278 */
uint32_t field_word_280(const uint8_t *base); /* 0x0155b298 */
void af_ctx_store_word_280(uint8_t *record, uint32_t value); /* 0x0155b2a0 */
uint32_t field_word_2dc(const uint8_t *base); /* 0x0155b2c0 */
void af_ctx_store_word_2dc(uint8_t *record, uint32_t value); /* 0x0155b2c8 */
uint32_t field_word_2e0(const uint8_t *base); /* 0x0155b2e8 */
void af_ctx_store_word_2e0(uint8_t *record, uint32_t value); /* 0x0155b2f0 */
uint32_t af_ctx_load_word_1c8(const uint8_t *record); /* 0x0155b310 */
void af_ctx_store_word_1c8(uint8_t *record, uint32_t value); /* 0x0155b318 */
uint32_t af_ctx_load_word_184(const uint8_t *record); /* 0x0155b338 */
void af_ctx_store_word_184(uint8_t *record, uint32_t value); /* 0x0155b340 */
uint32_t af_ctx_load_word_1d0(const uint8_t *record); /* 0x0155b360 */
void af_ctx_store_word_1d0(uint8_t *record, uint32_t value); /* 0x0155b368 */
uint32_t field_word_288(const uint8_t *base); /* 0x0155b388 */
void af_ctx_store_word_288(uint8_t *record, uint32_t value); /* 0x0155b390 */
uint32_t field_word_294(const uint8_t *base); /* 0x0155b3b0 */
void af_ctx_store_word_294(uint8_t *record, uint32_t value); /* 0x0155b3b8 */
uint16_t field_half_2bc(const uint8_t *base); /* 0x0155b3d8 */
void af_ctx_store_half_2bc(uint8_t *record, uint16_t value); /* 0x0155b3e0 */
uint16_t field_half_2be(const uint8_t *base); /* 0x0155b400 */
void af_ctx_store_half_2be(uint8_t *record, uint16_t value); /* 0x0155b408 */
uint32_t field_word_284(const uint8_t *base); /* 0x0155b428 */
void af_ctx_store_word_284(uint8_t *record, uint32_t value); /* 0x0155b430 */
uint32_t af_ctx_load_word_28c(const uint8_t *record); /* 0x0155b450 */
void af_ctx_store_word_28c(uint8_t *record, uint32_t value); /* 0x0155b458 */
uint32_t af_ctx_load_word_1d4(const uint8_t *record); /* 0x0155b474 */
void af_ctx_store_word_1d4(uint8_t *record, uint32_t value); /* 0x0155b47c */
uint32_t field_word_2e4(const uint8_t *base); /* 0x0155b49c */
void af_ctx_store_word_2e4(uint8_t *record, uint32_t value); /* 0x0155b4a4 */
uint32_t field_word_1d8(const uint8_t *base); /* 0x0155b4c4 */
void af_ctx_store_word_1d8(uint8_t *record, uint32_t value); /* 0x0155b4cc */
uint32_t field_word_290(const uint8_t *base); /* 0x0155b4ec */
void af_ctx_store_word_290(uint8_t *record, uint32_t value); /* 0x0155b4f4 */
uint32_t field_word_1dc(const uint8_t *base); /* 0x0155b518 */
void af_ctx_store_word_1dc(uint8_t *record, uint32_t value); /* 0x0155b520 */
uint32_t field_word_1e0(const uint8_t *base); /* 0x0155b544 */
void af_ctx_store_word_1e0(uint8_t *record, uint32_t value); /* 0x0155b54c */
uint32_t af_ctx_load_word_29c(const uint8_t *record); /* 0x0155b56c */
void af_ctx_store_word_29c(uint8_t *record, uint32_t value); /* 0x0155b574 */
uint32_t field_word_1e4(const uint8_t *base); /* 0x0155b594 */
void af_ctx_store_word_1e4(uint8_t *record, uint32_t value); /* 0x0155b59c */
uint32_t field_word_1e8(const uint8_t *base); /* 0x0155b5bc */
void af_ctx_store_word_1e8(uint8_t *record, uint32_t value); /* 0x0155b5c4 */
uint32_t af_ctx_load_word_1ec(const uint8_t *record); /* 0x0155b604 */
void af_ctx_store_word_1ec(uint8_t *record, uint32_t value); /* 0x0155b60c */
uint32_t field_word_2a0(const uint8_t *base); /* 0x0155b62c */
void af_ctx_store_word_2a0(uint8_t *record, uint32_t value); /* 0x0155b634 */
uint32_t field_word_2a4(const uint8_t *base); /* 0x0155b654 */
void af_ctx_store_word_2a4(uint8_t *record, uint32_t value); /* 0x0155b65c */
uint64_t field_qword_2f0(const uint8_t *base); /* 0x0155b678 */
void af_ctx_store_flags_2f0(uint8_t *record, uint64_t value); /* 0x0155b680 */
uint32_t field_word_1f0(const uint8_t *base); /* 0x0155b69c */
void af_area_write_u32_e0(uint8_t *entry, uint32_t value); /* 0x0155b6bc */
void af_ctx_store_word_1f0(uint8_t *record, uint32_t value); /* 0x0155b6c4 */
uint64_t af_ctx_load_u16x3_80(const uint8_t *record); /* 0x0155b6e4 */
void af_ctx_store_u16x3_80(uint8_t *record, uint64_t value); /* 0x0155b708 */
uint32_t af_ctx_load_word_2a8(const uint8_t *record); /* 0x0155b734 */
void af_ctx_store_word_2a8(uint8_t *record, uint32_t value); /* 0x0155b73c */
uint64_t af_ctx_load_qword_4(const uint8_t *record); /* 0x0155b758 */
void af_ctx_store_qword_4(uint8_t *record, uint64_t value); /* 0x0155b760 */
uint32_t af_ctx_load_word_1f4(const uint8_t *record); /* 0x0155b77c */
void af_ctx_store_word_1f4(uint8_t *record, uint32_t value); /* 0x0155b784 */
uint32_t field_word_2ac(const uint8_t *base); /* 0x0155b7a0 */
void af_ctx_store_word_2ac(uint8_t *record, uint32_t value); /* 0x0155b7a8 */
uint32_t field_word_1f8(const uint8_t *base); /* 0x0155b7c4 */
void af_ctx_store_word_1f8(uint8_t *record, uint32_t value); /* 0x0155b7cc */
uint32_t field_word_1fc(const uint8_t *base); /* 0x0155b7e8 */
void af_ctx_store_word_1fc(uint8_t *record, uint32_t value); /* 0x0155b7f0 */
uint32_t field_word_2e8(const uint8_t *base); /* 0x0155b810 */
void af_ctx_store_word_2e8(uint8_t *record, uint32_t value); /* 0x0155b818 */
uint32_t af_ctx_load_word_200(const uint8_t *record); /* 0x0155b834 */
void af_ctx_store_word_200(uint8_t *record, uint32_t value); /* 0x0155b83c */
uint32_t af_ctx_load_word_2b8(const uint8_t *record); /* 0x0155b858 */
void af_ctx_store_word_2b8(uint8_t *record, uint32_t value); /* 0x0155b860 */
void af_handle_table_reset(void); /* 0x0155b87c */
uint32_t af_context_default_slot_index(void); /* 0x0155b950 */
void af_context_default_slot_set(uint32_t slot); /* 0x0155b95c */
uint32_t af_handle_free_entry_find(void); /* 0x0155b98c */
uint32_t af_handle_serial_next(void); /* 0x0155ba08 */
uint32_t af_handle_entry_claim(uint32_t handle, uint32_t slot); /* 0x0155ba78 */
uint32_t af_handle_entry_permissions_set(uint32_t handle, const uint8_t *template_data); /* 0x0155bacc */
void af_handle_entry_clear(uint32_t handle); /* 0x0155bb60 */
uint32_t af_context_entry_serial(uint32_t index); /* 0x0155bbe8 */
_Bool af_context_section_write_allowed(uint32_t handle, uint32_t section); /* 0x0155bc54 */
_Bool af_context_section_read_allowed(uint32_t handle, uint32_t section); /* 0x0155bcbc */
uint32_t af_context_slot_index(uint32_t handle); /* 0x0155bd18 */
uint32_t af_handle_slot_in_use(uint32_t slot); /* 0x0155bd64 */
void af_context_record_clone_default(uint32_t slot); /* 0x0155bda8 */
void af_machine0_empty_step(void); /* 0x0155bddc */
uint32_t af_stream_region_register_stub(uint32_t id, uint64_t address, uint32_t size); /* 0x0155bde0 */
void af_stream_region_unregister_stub(uint32_t id); /* 0x0155bde8 */
uint32_t af_stream_region_register(uint32_t region, uint64_t address, uint32_t size); /* 0x0155bdec */
uint32_t lens_state_machine_step(uint32_t machine, uint32_t event, uint32_t arg); /* 0x0155bdf4 */
void lens_event_state_dispatch(uint32_t event, uint32_t arg); /* 0x0155bf00 */
void lens_u16_table_clear(void); /* 0x0155d9bc */
uint32_t lens_event_set_b_machine_00_step(uint32_t event, uint32_t arg); /* 0x01564ea8 */
void lens_backlash_pair_step(int16_t from, int16_t to, const uint16_t previous[2], uint16_t next[2]); /* 0x01565800 */
void lens_position_record_notify(const struct lens_position_record *record); /* 0x015658e4 */
uint32_t lens_focus_move_to_position(int16_t position, uint32_t mode, int32_t row, uint32_t context); /* 0x01565ab8 */
void lensdc_log_marker(void); /* 0x01565cc0 */
_Bool lens_axis_ready_query(uint32_t axis, uint32_t mask); /* 0x01565e08 */
_Bool lens_zoom_faulted(void); /* 0x01565ee0 */
_Bool lens_focus_faulted(void); /* 0x01565f34 */
uint32_t lens_axis_fault_word(void); /* 0x01565f50 */
void lens_focus_drive_current_frame(uint32_t event); /* 0x01566000 */
void lens_axis_state_event(uint32_t event); /* 0x015660d4 */
void lens_slot_pending_set(uint32_t slot, uint32_t value); /* 0x015661fc */
void lens_slot_update(uint32_t slot, int arm); /* 0x01566218 */
void lens_slot_17_cancel(void); /* 0x015663b0 */
void lens_command_dispatch(uint32_t event); /* 0x01566524 */
void lens_axis_hooks_run(void); /* 0x01566634 */
void lens_axis_request(uint32_t kind); /* 0x015666e0 */
void lens_axis_request_if_idle(uint32_t kind); /* 0x01566740 */
void lens_notify_focus_fault(void); /* 0x01566aec */
void lens_notify_iris_fault(void); /* 0x01566b14 */
void lens_notify_position_event(uint32_t kind, uint32_t value); /* 0x01566b78 */
void lens_comm_status_check_row(void); /* 0x01566dbc */
uint32_t lens_move_slot_peek(uint32_t kind, uint32_t *out_flag, int16_t *out_position, uint32_t *out_value); /* 0x01566e38 */
void lens_move_request_reset(void); /* 0x01566f44 */
void lens_calibration_mode_update(uint32_t temperature); /* 0x015671dc */
void lens_convert_context_reset(void); /* 0x0156732c */
void lens_zone_from_comm_status(uint32_t *index_out, uint16_t *fraction_out); /* 0x015673ac */
int16_t lens_position_convert_saved_args(uint32_t context, int32_t from_row, int32_t from_id, int32_t to_row, int32_t to_id, int16_t position); /* 0x01567528 */
uint32_t lens_ident_record_matches(const struct LensIdentRecord *record); /* 0x015679b0 */
void lens_latch_frame_state(void); /* 0x01567a70 */
void lens_latch_notify(void); /* 0x01567b40 */
void lens_latch_arm(void); /* 0x01567bac */
void lens_control_reset_position_state(void); /* 0x0156803c */
void lens_backlash_pair_compute(int16_t first, int16_t second, int16_t pair[2]); /* 0x01568060 */
void lens_focus_state_field_read(void); /* 0x015680f4 */
void lens_slot_27_complete(void); /* 0x01568148 */
uint32_t lens_backlash_range_clip(int16_t reference, int16_t value, uint32_t direction, int16_t *limit_pos, uint16_t *overshoot); /* 0x01568198 */
void lens_backlash_history_record(uint32_t direction_used, uint32_t direction, uint32_t same, uint32_t mode, int16_t target, int16_t aux, int16_t current, int16_t to, int16_t from, const uint16_t *previous_pair, const uint16_t *new_pair, uint32_t idle); /* 0x015682a0 */
uint32_t lens_register_move_handler(uint32_t kind); /* 0x015683ac */
uint32_t lens_register_state_handler(void); /* 0x01568440 */
void lens_profile_trace_label(uint32_t profile); /* 0x015684c4 */
void lens_focus_timer_set(uint32_t enable); /* 0x01568694 */
void lens_caf_receive_latest_position(void); /* 0x01568724 */
void lens_pending_pair_flush(void); /* 0x015687c8 */
void lens_event_pre_dispatch(uint32_t event, uint32_t context); /* 0x01568818 */
void lens_slot_15_complete(uint32_t status); /* 0x01569100 */
void lens_slot_14_complete(void); /* 0x01569720 */
void lens_slot_0d_complete(void); /* 0x01569b68 */
void lens_relative_move_offset_update(void); /* 0x01569cf8 */
void lens_caf_position_move(uint32_t kind); /* 0x01569d3c */
uint32_t lens_descriptor_value(uint32_t index); /* 0x01569e54 */
uint32_t lens_descriptor_field(uint32_t index); /* 0x01569e8c */
void lens_focus_position_read_notify(void); /* 0x0156a034 */
void lens_row_report(void); /* 0x0156a80c */
void lens_iris_start_move(void); /* 0x0156a904 */
void lens_iris_code_record(void); /* 0x0156a9e8 */
void lens_mode_3_to_8_apply(void); /* 0x0156acc4 */
void lens_mode_dispatch(void); /* 0x0156ad90 */
void lens_slot_28_complete(void); /* 0x0156ade4 */
void lens_zdp_command_traced(uint32_t value, uint32_t use_handler); /* 0x0156ae20 */
void lens_send_command_16c3(void); /* 0x0156af08 */
uint32_t lens_zoom_state(void); /* 0x0156af98 */
uint32_t lens_row_index(void); /* 0x0156afac */
uint32_t lens_focus_default_or_param(void); /* 0x0156afc0 */
uint32_t lens_row_index_checked(void); /* 0x0156b000 */
_Bool lens_row_index_valid(int32_t index); /* 0x0156b094 */
uint32_t lens_prepare_state_a(void); /* 0x0156b0a8 */
int16_t focus_current_position(void); /* 0x0156b0bc */
uint16_t af_backlash_steps(void); /* 0x0156b0d0 */
_Bool af_lens_idle_check(void); /* 0x0156b0f4 */
uint32_t focus_lens_direction_code(void); /* 0x0156b108 */
uint32_t lens_iris_state(void); /* 0x0156b1b8 */
uint32_t af_lens_code_current(void); /* 0x0156b1cc */
uint32_t lens_iris_position_current(void); /* 0x0156b1f4 */
uint32_t af_lens_mode_word(void); /* 0x0156b21c */
_Bool lens_iris_idle_check(void); /* 0x0156b248 */
uint32_t af_lens_state_const_2_a(void); /* 0x0156b25c */
uint32_t af_lens_state_const_2_b(void); /* 0x0156b264 */
uint32_t af_lens_state_const_2_c(void); /* 0x0156b26c */
void lens_queue_send_16c6(uint64_t completion, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x0156b33c */
uint32_t lens_queue_send_16cb(uint64_t completion, uint32_t arg1, uint32_t arg2); /* 0x0156b644 */
uint32_t lens_queue_send_move_c(uint64_t completion, uint32_t a, uint32_t time, int16_t delta, uint32_t direction, uint32_t delta_valid, uint32_t reserved, uint32_t mode); /* 0x0156b7b4 */
uint32_t lens_queue_send_move_a(uint64_t completion, int16_t position, uint32_t direction, uint32_t arg_10, uint32_t arg_14, uint32_t mode, uint32_t arg_1c); /* 0x0156b90c */
uint32_t af_request_171c_send(void); /* 0x0156bac8 */
void lens_queue_send_delta(uint64_t completion, int16_t delta, uint32_t direction, uint32_t time, uint32_t delta_valid, uint32_t reserved, uint32_t profile, uint32_t four); /* 0x0156bb18 */
uint32_t af_lens_send_relative_move_profile_5(void (*done)(void), int16_t delta, uint32_t direction, uint32_t time, uint32_t delta_valid, uint32_t reserved, uint32_t profile, uint32_t four); /* 0x0156bc34 */
void lens_queue_send_value_16d1(uint32_t value, uint32_t profile); /* 0x0156bd54 */
void lens_queue_send_value_profile0(uint32_t value); /* 0x0156bddc */
uint32_t af_lens_send_command_16d3(void); /* 0x0156bdf4 */
uint32_t lens_send_relative_move(int16_t target_pulses, uint32_t caller_value_1c, uint32_t caller_value_20); /* 0x0156bec4 */
void lens_caf_send_position(int16_t position); /* 0x0156bfcc */
uint32_t lens_queue_send_callback(uint64_t callback); /* 0x0156c100 */
uint32_t lens_send_prepare_special(uint64_t completion, uint32_t lens_code, uint32_t a, uint32_t b, uint32_t c, uint32_t mode); /* 0x0156c290 */
uint32_t lens_send_prepare(uint64_t completion, uint32_t key, uint32_t a, uint32_t b, uint32_t c, uint32_t mode); /* 0x0156c348 */
int af_lens_send_command_171b(void); /* 0x0156c43c */
uint32_t lens_call_when_ready(void (*callback)(void)); /* 0x0156c480 */
void lens_queue_send_16f5(uint32_t first, uint32_t second); /* 0x0156c4a4 */
void lens_queue_send_16f4_16fb(uint32_t kind, uint32_t arg1, uint32_t arg2); /* 0x0156c754 */
void lens_queue_send_1702(uint32_t argument); /* 0x0156ca58 */
void lens_handler_42(uint32_t state); /* 0x0156cad0 */
void lens_handler_47(uint32_t state); /* 0x0156cb84 */
void lens_handler_43(uint32_t state); /* 0x0156cbf0 */
void lens_queue_send_1714(void); /* 0x0156cd70 */
void lens_state_handler(void); /* 0x0156cdc0 */
uint32_t lens_axis_ready_latch(void); /* 0x0156cedc */
uint32_t lens_calibration_temperature_c(void); /* 0x0156d018 */
uint32_t seed_clock_a(void); /* 0x0156d024 */
uint32_t lens_queue_send_unit_update(uint32_t a, uint32_t value, uint32_t flag); /* 0x0156d040 */
uint32_t lens_row_changed_take(void); /* 0x0156d0f8 */
void af_unit_register_callback(uint64_t callback, uint8_t arg); /* 0x0156d330 */
void lens_queue_send_16e0(uint64_t argument); /* 0x0156d3ac */
void lens_queue_send_1723(uint32_t word, uint32_t halfword); /* 0x0156d41c */
void lens_queue_send_16e1(uint64_t argument, uint32_t value); /* 0x0156d498 */
void lens_zone_query_zoom(uint32_t *index, uint16_t *fraction); /* 0x0156d9d8 */
void lens_zone_query_impl(uint32_t *index, uint16_t *fraction); /* 0x0156da34 */
void af_lens_zone_query(uint32_t *index, uint16_t *fraction); /* 0x0156da78 */
void lens_control_reset_saved_position(void); /* 0x0156dac0 */
uint32_t lens_control_initialize_task(void); /* 0x0156dad8 */
void af_lens_send_range_command(void (*done)(void), int16_t value, int16_t inf, int16_t mod, uint32_t code, uint32_t flag, uint32_t word); /* 0x0156dc40 */
uint32_t af_lens_move_time_from_config(uint32_t mode, uint32_t scale); /* 0x0156dd6c */
int32_t af_lens_travel_to_limit(uint32_t end, uint32_t arg); /* 0x0156df00 */
void af_lens_send_command_17(void (*done)(void), uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e); /* 0x0156df90 */
uint32_t af_lens_run_command_15e2(void); /* 0x0156e01c */
void af_lens_run_command_15e1(uint32_t argument); /* 0x0156e030 */
uint32_t lens_focus_word_matches(uint32_t unused, uint32_t value); /* 0x0156e27c */
int16_t lens_position_convert(uint32_t id_a, uint32_t id_b, uint32_t direction_a, uint32_t direction_b, int16_t position, const uint32_t *rest, const void *table); /* 0x0156e344 */
void af_memory_clear_0x154(void *dst); /* 0x0156e48c */
uint32_t lens_fault_mask(void); /* 0x0156e5c4 */
void lens_queue_send_16e8(uint64_t argument); /* 0x0156e618 */
_Bool lens_focus_backlash_offset(uint64_t snapshot_a, uint64_t snapshot_b, uint32_t mode, int16_t *out); /* 0x0156eb2c */
void lens_focus_snapshot_get(struct LensFocusSnapshot *out); /* 0x0156ec20 */
void af_lens_send_code_command(uint32_t input); /* 0x0156ecdc */
void af_aperture_change_record(uint32_t value); /* 0x0156ed5c */
void lens_queue_send_16eb(uint64_t word_00, uint32_t word_08, uint32_t word_0c, uint32_t word_10, uint32_t word_14); /* 0x0156ee0c */
void lens_queue_send_16ee(uint32_t argument); /* 0x0156f190 */
int32_t lens_drive_status_reply_callback(uint32_t status, const struct lens_drive_reply *reply); /* 0x0156f218 */
int32_t lens_status_reply_callback(uint32_t status, const uint32_t *reply); /* 0x0156f26c */
int32_t lens_info_reply_callback(uint32_t arg0, void *arg1); /* 0x0156f2b4 */
void lens_position_reply_callback(uint32_t status, int16_t position); /* 0x0156f2f4 */
int32_t lens_iris_reply_callback(uint32_t arg0, const uint64_t *arg1); /* 0x0156f320 */
uint32_t lens_zoom_state_raw(void); /* 0x0156fb2c */
uint32_t lens_row_index_raw(void); /* 0x0156fb58 */
void lens_zoom_command_if_active(uint32_t argument); /* 0x0156fb64 */
_Bool lens_focus_idle_raw(void); /* 0x0156fbd0 */
uint32_t lens_focus_state_raw(void); /* 0x0156fc10 */
int16_t lens_current_position(void); /* 0x0156fc60 */
uint32_t lens_focus_direction_raw(void); /* 0x0156fc6c */
_Bool lens_iris_idle_raw(void); /* 0x0156fc98 */
uint32_t lens_iris_state_raw(void); /* 0x0156fcd8 */
uint32_t lens_code_primary(void); /* 0x0156fd20 */
uint32_t lens_code_alternate(void); /* 0x0156fd3c */
uint32_t lens_iris_f_number_current(void); /* 0x0156fd58 */
uint32_t lens_iris_position_primary(void); /* 0x0156fd74 */
uint32_t lens_iris_position_alternate(void); /* 0x0156fd80 */
void lens_focus_position_request(void (*callback)(uint32_t, int16_t), uint8_t option); /* 0x01570024 */
void lens_iris_reply_decode(const void *reply, uint32_t reply_aux, uint32_t *input_out, uint32_t *packed_out); /* 0x01570704 */
void lens_position_wait(uint32_t event); /* 0x01570898 */
uint32_t lens_status_refresh(void); /* 0x015708cc */
void lens_command_wait_0200(void); /* 0x01570b34 */
uint32_t lens_focus_position_read(uint8_t option); /* 0x0157100c */
uint32_t lens_info_read(void); /* 0x015710d4 */
uint32_t lens_iris_position_read(void); /* 0x01571178 */
void lens_runtime_state_reset(void); /* 0x01572240 */
void lens_focus_active_set(uint32_t value); /* 0x01572334 */
void lens_iris_active_set(uint32_t value); /* 0x01572340 */
uint32_t lens_iris_active_get(void); /* 0x01572364 */
void lens_status_and_position_refresh(void); /* 0x015723c4 */
uint32_t lens_drive_status_read(void); /* 0x015728a8 */
void lens_focus_refresh_abort(void); /* 0x01572990 */
void lens_focus_refresh(void); /* 0x015729a4 */
void lens_focus_refresh_with_direction(int force_status, int16_t delta, uint32_t direction_request); /* 0x01572a48 */
void lens_focus_command_wait_0100(uint32_t value, uint32_t mode); /* 0x0157355c */
void lens_record_ring_advance(void); /* 0x01573678 */
void lens_focus_backlash_update(void); /* 0x015736f0 */
void lens_iris_refresh_abort(void); /* 0x01573934 */
void lens_iris_refresh(void); /* 0x01573948 */
void lens_zoom_refresh(void); /* 0x015739fc */
uint32_t lens_iris_position_query(void); /* 0x015748c0 */
uint32_t lens_code_config_byte(uint32_t input); /* 0x01574944 */
uint32_t lens_focus_position_query(void); /* 0x0157499c */
void lens_register_handler_42(void (*handler)(uint32_t)); /* 0x01574c5c */
void lens_register_handler_43(void (*handler)(uint32_t)); /* 0x01574c80 */
void lens_register_handler_47(void (*handler)(uint32_t)); /* 0x01574ca4 */
void lens_register_state_handler_a(void (*handler)(void)); /* 0x01574cc8 */
void lens_register_state_handler_b(void (*handler)(void)); /* 0x01574cec */
void lens_exposure_tables_refresh(void); /* 0x01574e0c */
void af_detection_center_resolve(int32_t a, int32_t b, int16_t c, void *d, void *e, void *f, void *g, void *out); /* 0x01574e5c */
void lens_drive_limit_distance(int16_t *out, int16_t position); /* 0x01576d34 */
void peripheral_output_initialize_request(int32_t (*callback)(int32_t), uint32_t skip_task); /* 0x01576f78 */
void device_service_finalize_output(void); /* 0x01577214 */
int16_t af_current_temperature_offset(uint32_t index); /* 0x015773e8 */
uint8_t af_temperature_offset_class(int16_t offset); /* 0x01577558 */
int16_t af_temperature_offset_by_kind(uint32_t id); /* 0x0157769c */
uint32_t af_offset_threshold_bucket(int16_t value); /* 0x01577730 */
void af_area_offset_adjust(uint32_t variant, const uint32_t size[2], const uint16_t *aspect, uint32_t out[4]); /* 0x0157783c */
void af_aspect_pair_counts(const uint16_t *aspect, uint32_t out[2]); /* 0x0157792c */
int32_t af_sensor_aspect_below(const uint16_t aspect[2]); /* 0x015779cc */
void af_area_map_rect_base(uint32_t mode, uint32_t variant, const uint32_t size[2], const uint16_t aspect[2], const int8_t pair[2], const uint32_t unit[2], uint32_t *out); /* 0x01577a10 */
void af_box_intersect(const uint32_t box[4], uint32_t rect[4]); /* 0x01577e34 */
void af_area_map_rect(uint32_t mode, uint32_t variant, uint16_t scale, const uint32_t size[2], const void *aspect, const uint8_t pair[2], const uint32_t unit[2], uint32_t *out); /* 0x01577ed8 */
uint32_t af_area_kind_variant_index(uint32_t kind, uint32_t variant); /* 0x01578270 */
uint8_t af_aspect_index(const int16_t *aspect, int32_t a, int32_t b); /* 0x0157829c */
uint32_t is_zero(int32_t value); /* 0x01578364 */
void sensor_aspect_read(uint16_t out[2]); /* 0x01578370 */
void vgFlush(void); /* 0x01578648 */
void vgSeti(uint32_t arg0, uint32_t arg1); /* 0x015789bc */
void vgSetfv(uint32_t arg0, uint32_t arg1, float *arg2); /* 0x01578a10 */
void vgSetiv(uint32_t arg0, uint32_t arg1, float *arg2); /* 0x01578a74 */
uint32_t vgGeti(uint32_t arg0); /* 0x01578b40 */
uint32_t vgGetVectorSize(uint32_t arg0); /* 0x01578bac */
void vgGetfv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x01578c18 */
void vgGetiv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x01578c7c */
void vgSetParameteriv(uint32_t arg0, uint32_t arg1, uint32_t arg2, void *arg3); /* 0x015791b0 */
uint32_t vgCreatePath(uint32_t path_format, uint32_t datatype, float scale, float bias, int32_t segment_capacity, int32_t coord_capacity, uint32_t capabilities); /* 0x01579c18 */
void vgClearPath(uint32_t arg0, uint32_t arg1); /* 0x01579ccc */
void vgDestroyPath(uint32_t arg0); /* 0x01579d20 */
void vgRemovePathCapabilities(uint32_t arg0, uint32_t arg1); /* 0x01579d84 */
uint32_t vgGetPathCapabilities(uint32_t arg0); /* 0x01579dd8 */
void vgAppendPath(uint32_t arg0, uint32_t arg1); /* 0x01579e44 */
void vgTransformPath(uint32_t arg0, uint32_t arg1); /* 0x01579f70 */
void vgDestroyPaint(uint32_t arg0); /* 0x0157a36c */
void vgSetPaint(uint32_t arg0, uint32_t arg1); /* 0x0157a3d0 */
uint32_t vgGetPaint(uint32_t arg0); /* 0x0157a424 */
void vgSetColor(uint32_t arg0, uint32_t arg1); /* 0x0157a490 */
uint32_t vgGetColor(uint32_t arg0); /* 0x0157a4e4 */
void vgPaintPattern(uint32_t arg0, uint32_t arg1); /* 0x0157a550 */
void vgDestroyImage(uint32_t arg0); /* 0x0157a634 */
void vgImageSubData(uint32_t arg0, uint64_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4, uint32_t arg5, uint32_t arg6, uint32_t arg7); /* 0x0157a714 */
uint32_t vgGetParent(uint32_t arg0); /* 0x0157a8f8 */
void vgColorMatrix(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x0157ae88 */
void vgDestroyMaskLayer(uint32_t arg0); /* 0x0157b630 */
uint32_t vgCreateFont(uint32_t arg0); /* 0x0157b7cc */
void vgDestroyFont(uint32_t arg0); /* 0x0157b838 */
void vgClearGlyph(uint32_t arg0, uint32_t arg1); /* 0x0157b99c */
uint32_t vgCreateImageDataDMP(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint64_t arg4, uint32_t arg5); /* 0x0157bf78 */
void vg_lock_control(uint32_t op, uint32_t index); /* 0x0157c7c8 */
void vg_command_buffer_reset(struct vg_command_context *context); /* 0x0157d10c */
uint64_t vg_handle_slot_address(struct vg_handle_domain *domain, uint32_t handle); /* 0x0157d654 */
void vg_handle_pool_foreach(struct vg_handle_domain *domain, void (*visit)(void *arg, uint64_t slot_address), void *arg); /* 0x0157e00c */
void vg_handle_domain_destroy(struct vg_domain *domain); /* 0x0157e104 */
void vg_command_buffer_submit(struct vg_command_context *context); /* 0x0157e1e0 */
uint64_t vg_set_error(struct vg_error_state *state, uint32_t error); /* 0x0157f034 */
void vg_font_free_unreferenced(struct vg_font_context *context, struct vg_font *font); /* 0x0157fbd8 */
void vg_font_release_reference(struct vg_font_context *context, struct vg_font *font); /* 0x0157fc28 */
uint32_t vg_create_font_impl(struct vg_font_state *state, int32_t capacity); /* 0x0157fcd4 */
void vg_destroy_font_impl(struct vg_font_state *state, uint32_t handle); /* 0x0157fd6c */
void vg_clear_glyph_impl(struct vg_font_state *state, uint32_t font_handle, uint32_t glyph_index); /* 0x01580338 */
void vg_command_buffer_chain_pending(struct vg_command_context *context); /* 0x01580d28 */
void vg_release_batches(struct vg_release_batch *batch); /* 0x015813ec */
void vg_command_write(struct vg_command_context *context, uint8_t stream_select, uint32_t header, const void *data, uint32_t count, uint32_t element_size); /* 0x015818c0 */
void vg_list_remove_matching(struct vg_list_object *object); /* 0x01584d8c */
uint64_t vg_handle_slot_address_locked(struct vg_path_registry *registry, uint32_t handle); /* 0x015851bc */
struct vg_removed_object *vg_handle_remove(struct vg_path_registry *registry, uint32_t handle); /* 0x01585230 */
void vg_object_commit_kinds(struct vg_flush_context *context, struct vg_flush_object *object); /* 0x01586fe8 */
void vg_object_flush_surface(struct vg_flush_context *context, struct vg_flush_owner *owner, struct vg_flush_object *object); /* 0x01587058 */
void vg_object_flush_dirty(struct vg_flush_context *context, struct vg_flush_object *object); /* 0x01587258 */
void vg_set_pixels_impl(struct vg_state *state, int32_t dx, int32_t dy, uint32_t handle, int32_t sx, int32_t sy, int32_t width, int32_t height); /* 0x0158997c */
void vg_destroy_image_impl(struct vg_image_state *state, uint32_t handle); /* 0x0158a704 */
void vg_fill_mask_layer_impl(struct vg_mask_state *state, uint64_t handle, int32_t x, int32_t y, int32_t width, int32_t height, float value); /* 0x0158b670 */
uint32_t vg_get_parent_impl(struct vg_image_state *state, uint32_t handle); /* 0x0158c0b8 */
void vg_color_matrix_impl(struct vg_state *state, uint32_t destination_handle, uint32_t source_handle, const float *matrix); /* 0x0158c1e4 */
void vg_paint_free_if_unreferenced(struct vg_context *context, struct vg_paint *paint); /* 0x0158f670 */
void vg_set_paint_impl(struct vg_state *state, uint32_t paint_handle, uint32_t modes); /* 0x0158f848 */
uint32_t vg_get_paint_impl(struct vg_state *state, uint32_t mode); /* 0x0158f988 */
void vg_set_color_impl(struct vg_state *state, uint32_t paint_handle, uint32_t rgba); /* 0x0158f9e4 */
void vg_paint_pattern_impl(struct vg_state *state, uint32_t paint_handle, uint32_t image_handle); /* 0x0158fa6c */
int32_t vg_paint_parameter_vector_size(struct vg_error_state *param_1, uint8_t *param_2, int32_t param_3); /* 0x01590438 */
int32_t vg_paint_get_parameter_vector_size(struct vg_state *state, uint64_t handle, int32_t type); /* 0x01590518 */
uint32_t vg_get_color_impl(struct vg_state *state, uint32_t paint_handle); /* 0x01590bb4 */
float vg_paint_get_parameterf(struct vg_state *state, uint64_t handle, int32_t type); /* 0x01590cb4 */
int32_t vg_paint_get_parameteri(struct vg_state *state, uint64_t handle, int32_t type); /* 0x01590d08 */
uint32_t vg_get_vector_size_impl(struct vg_state *state, uint32_t type); /* 0x01592970 */
void vg_get_values(uint8_t *vg, uint32_t id, int32_t count, void *out, uint8_t as_float_byte); /* 0x01592c10 */
void vg_set_values_impl(struct vg_state *state, uint32_t type, int32_t count, const void *values, uint8_t is_float); /* 0x015943f0 */
void vg_setf_impl(struct vg_state *state, uint32_t type, float value); /* 0x0159583c */
void vg_seti_impl(struct vg_state *state, uint32_t type, uint32_t value); /* 0x01595894 */
uint32_t vg_geti_impl(struct vg_state *state, uint32_t type); /* 0x01595948 */
void vg_object_release(struct vg_object *object, uint8_t bracketed); /* 0x015998c0 */
void vg_destroy_path_impl(struct vg_state *state, uint32_t handle); /* 0x01599be4 */
uint32_t vg_create_path_impl(struct vg_state *state, uint32_t path_format, uint32_t datatype, float scale, float bias, int32_t segment_capacity, int32_t coord_capacity, uint32_t capabilities); /* 0x01599c2c */
uint32_t vg_get_path_capabilities_impl(struct vg_state *state, uint32_t handle); /* 0x01599e9c */
void vg_remove_path_capabilities_impl(struct vg_state *state, uint32_t handle, uint32_t mask); /* 0x01599ee0 */
void vg_clear_path_impl(struct vg_state *state, uint32_t handle, uint32_t capabilities); /* 0x01599f2c */
void vg_append_path_impl(struct vg_state *state, uint32_t dst_handle, uint32_t src_handle); /* 0x01599fd0 */
void vg_transform_path_impl(struct vg_state *state, uint32_t dst_handle, uint32_t src_handle); /* 0x0159af9c */
float vg_path_length_impl(struct vg_state *state, uint64_t path_handle, int32_t start_segment, int32_t num_segments); /* 0x0159d7b4 */
void vg_rotate_impl(void *state, float angle); /* 0x015a0b5c */
uint32_t vgu_compute_warp_quad_to_square(float *matrix, float sx0, float sy0, float sx1, float sy1, float sx2, float sy2, float sx3, float sy3); /* 0x015a4260 */
uint32_t vguComputeWarpSquareToQuad(float *matrix, float sx0, float sy0, float sx1, float sy1, float sx2, float sy2, float sx3, float sy3); /* 0x015a432c */
uint32_t *gles_command_reserve(uint8_t *state, uint32_t size); /* 0x015a465c */
void gles_command_commit(uint8_t *state, uint32_t *end); /* 0x015a4850 */
void gles_draw_client_arrays(uint8_t *ctx, int32_t count, uint32_t type, const uint8_t *indices, uint32_t first); /* 0x015a4dc8 */
void gles_draw_arrays(void *ctx, uint32_t mode, int32_t first, int32_t count); /* 0x015a5454 */
void gles_draw_elements(void *ctx, uint32_t mode, int32_t count, uint32_t type, const void *indices); /* 0x015a578c */
uint64_t gles_record_error(void *arg0, uint32_t arg1); /* 0x015a6490 */
void gles_glClipPlanef(uint32_t arg0, void *arg1); /* 0x015a65b0 */
void gles_glDepthRangef(float near_value, float far_value); /* 0x015a6664 */
void gles_glFogfv(uint32_t arg0, void *arg1); /* 0x015a66fc */
void gles_glFrustumf(float left, float right, float bottom, float top, float near_value, float far_value); /* 0x015a6748 */
void gles_glGetClipPlanef(uint32_t arg0, void *arg1); /* 0x015a67c4 */
void gles_glGetFloatv(uint32_t arg0, void *arg1); /* 0x015a6810 */
void gles_glGetLightfv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a685c */
void gles_glGetMaterialfv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a68b8 */
void gles_glGetTexEnvfv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a6914 */
void gles_glGetTexParameterfv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a6970 */
void gles_glLightModelfv(uint32_t arg0, void *arg1); /* 0x015a6a18 */
void gles_glLightf(uint32_t light, uint32_t pname, float param); /* 0x015a6a64 */
void gles_glLightfv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a6ab8 */
void gles_glPointSize(float size); /* 0x015a6b14 */
void gles_glLoadMatrixf(void *arg0); /* 0x015a6b58 */
void gles_glMaterialf(uint32_t light, uint32_t pname, float param); /* 0x015a6b9c */
void gles_glMaterialfv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a6bf0 */
void gles_glMultMatrixf(void *arg0); /* 0x015a6c4c */
void gles_glOrthof(float left, float right, float bottom, float top, float near_value, float far_value); /* 0x015a6d6c */
void gles_glPointParameterfv(uint32_t arg0, void *arg1); /* 0x015a6e34 */
void gles_glPolygonOffset(float near_value, float far_value); /* 0x015a6ec4 */
void gles_glScalef(float x, float y, float z); /* 0x015a6f74 */
void gles_glTexEnvf(uint32_t target, uint32_t pname, float param); /* 0x015a6fd0 */
void gles_glTexEnvfv(uint32_t target, uint32_t pname, const float *params); /* 0x015a7028 */
void gles_glTexParameterf(uint32_t target, uint32_t pname, float param); /* 0x015a7088 */
void gles_glTexParameterfv(uint32_t target, uint32_t pname, const float *params); /* 0x015a70e0 */
void gles_glTranslatef(float x, float y, float z); /* 0x015a7140 */
void gles_glActiveTexture(uint32_t arg0); /* 0x015a719c */
void gles_glAlphaFuncx(uint32_t arg0, uint32_t arg1); /* 0x015a71e0 */
void gles_glBindBuffer(uint32_t arg0, uint32_t arg1); /* 0x015a722c */
void gles_glBindTexture(uint32_t arg0, uint32_t arg1); /* 0x015a7278 */
void gles_glClear(uint32_t arg0); /* 0x015a73e0 */
void gles_glClearColorx(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015a7424 */
void gles_glClearDepthx(uint32_t arg0); /* 0x015a7488 */
void gles_glClearStencil(uint32_t arg0); /* 0x015a74cc */
void gles_glClipPlanex(uint32_t arg0, void *arg1); /* 0x015a7554 */
void gles_glColor4ub(uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha); /* 0x015a75a0 */
void gles_glColor4x(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015a7604 */
void gles_glColorMask(uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha); /* 0x015a7668 */
void gles_glColorPointer(uint32_t arg0, uint32_t arg1, uint32_t arg2, void *arg3); /* 0x015a76cc */
void gles_glCopyTexImage2D(uint32_t target, uint32_t level, uint32_t internal_format, uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t border); /* 0x015a7870 */
void gles_glCopyTexSubImage2D(uint32_t target, uint32_t level, uint32_t internal_format, uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t border); /* 0x015a790c */
void gles_glCullFace(uint32_t arg0); /* 0x015a79a8 */
void gles_glDeleteBuffers(uint32_t arg0, void *arg1); /* 0x015a79ec */
void gles_glDeleteTextures(uint32_t arg0, void *arg1); /* 0x015a7a38 */
void gles_glDepthFunc(uint32_t arg0); /* 0x015a7a84 */
void gles_glDepthMask(uint32_t enabled); /* 0x015a7ac8 */
void gles_glDepthRangex(uint32_t arg0, uint32_t arg1); /* 0x015a7b0c */
void gles_glDrawArrays(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a7be8 */
void gles_glDrawElements(uint32_t arg0, uint32_t arg1, uint32_t arg2, void *arg3); /* 0x015a7c44 */
void gles_glFinish(void); /* 0x015a7d38 */
void gles_glFlush(void); /* 0x015a7d6c */
void gles_glFogxv(uint32_t arg0, void *arg1); /* 0x015a7dec */
void gles_glFrontFace(uint32_t arg0); /* 0x015a7e38 */
void gles_glFrustumx(int32_t left, int32_t right, int32_t bottom, int32_t top, int32_t near_value, int32_t far_value); /* 0x015a7e7c */
void gles_glGetBooleanv(uint32_t arg0, void *arg1); /* 0x015a7ef8 */
void gles_glGetBufferParameteriv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a7f44 */
void gles_glGetClipPlanex(uint32_t arg0, void *arg1); /* 0x015a7fa0 */
void gles_glGenBuffers(uint32_t arg0, void *arg1); /* 0x015a7fec */
void gles_glGenTextures(uint32_t arg0, void *arg1); /* 0x015a8038 */
void gles_glGetFixedv(uint32_t arg0, void *arg1); /* 0x015a80dc */
void gles_glGetIntegerv(uint32_t arg0, void *arg1); /* 0x015a8128 */
void gles_glGetLightxv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a8174 */
void gles_glGetMaterialxv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a81d0 */
void gles_glGetPointerv(uint32_t arg0, void *arg1); /* 0x015a822c */
void gles_glGetTexEnviv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a82c4 */
void gles_glGetTexEnvxv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a8320 */
void gles_glGetTexParameteriv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a837c */
void gles_glGetTexParameterxv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a83d8 */
void gles_glHint(uint32_t arg0, uint32_t arg1); /* 0x015a8434 */
uint8_t gles_glIsBuffer(uint32_t arg0); /* 0x015a8480 */
uint8_t gles_glIsEnabled(uint32_t arg0); /* 0x015a84e8 */
uint8_t gles_glIsTexture(uint32_t arg0); /* 0x015a8550 */
void gles_glLightModelxv(uint32_t arg0, void *arg1); /* 0x015a8604 */
void gles_glLightxv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a86a4 */
void gles_glLineWidthx(uint32_t arg0); /* 0x015a8700 */
void gles_glLoadIdentity(void); /* 0x015a8744 */
void gles_glLoadMatrixx(void *arg0); /* 0x015a8778 */
void gles_glLogicOp(uint32_t arg0); /* 0x015a87bc */
void gles_glMaterialxv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a8854 */
void gles_glMatrixMode(uint32_t arg0); /* 0x015a88b0 */
void gles_glMultMatrixx(void *arg0); /* 0x015a88f4 */
void gles_glMultiTexCoord4x(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4); /* 0x015a8938 */
void gles_glNormal3x(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a89ac */
void gles_glNormalPointer(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a8a08 */
void gles_glOrthox(int32_t left, int32_t right, int32_t bottom, int32_t top, int32_t near_value, int32_t far_value); /* 0x015a8a64 */
void gles_glPixelStorei(uint32_t arg0, uint32_t arg1); /* 0x015a8ae0 */
void gles_point_parameterx(uint32_t pname, int32_t param); /* 0x015a8b2c */
void gles_glPointParameterxv(uint32_t arg0, void *arg1); /* 0x015a8b78 */
void gles_glPointSizex(uint32_t arg0); /* 0x015a8bc4 */
void gles_glPolygonOffsetx(uint32_t arg0, uint32_t arg1); /* 0x015a8c08 */
void gles_glPopMatrix(void); /* 0x015a8c54 */
void gles_glPushMatrix(void); /* 0x015a8c88 */
void gles_glSampleCoveragex(int32_t value, uint32_t invert); /* 0x015a8e00 */
void gles_glScalex(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a8e4c */
void gles_glShadeModel(uint32_t arg0); /* 0x015a8f0c */
void gles_glStencilFunc(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a8f50 */
void gles_glStencilMask(uint32_t arg0); /* 0x015a8fac */
void gles_glStencilOp(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a8ff0 */
void gles_glTexCoordPointer(uint32_t arg0, uint32_t arg1, uint32_t arg2, void *arg3); /* 0x015a904c */
void gles_glTexEnvi(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a90b0 */
void gles_tex_envx(uint32_t target, uint32_t pname, int32_t param); /* 0x015a910c */
void gles_glTexEnviv(uint32_t target, uint32_t pname, const int32_t *params); /* 0x015a9160 */
void gles_glTexEnvxv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a91c0 */
void gles_tex_parameterx(uint32_t target, uint32_t pname, int32_t param); /* 0x015a9318 */
void gles_glTexParameteriv(uint32_t target, uint32_t pname, const int32_t *params); /* 0x015a936c */
void gles_glTexParameterxv(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a93cc */
void gles_glTranslatex(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a94cc */
void gles_glVertexPointer(uint32_t arg0, uint32_t arg1, uint32_t arg2, void *arg3); /* 0x015a9528 */
void gles_glViewport(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015a958c */
void gles_glPointSizePointerOES(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a95f0 */
void gles_glBlendEquationSeparateOES(uint32_t arg0, uint32_t arg1); /* 0x015a964c */
void gles_glBlendFuncSeparateOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015a9698 */
void gles_glDrawTexiOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4); /* 0x015a97b8 */
void gles_glDrawTexxOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4); /* 0x015a982c */
void gles_glDrawTexsvOES(void *arg0); /* 0x015a98a0 */
void gles_glDrawTexivOES(void *arg0); /* 0x015a98e4 */
void gles_glDrawTexxvOES(void *arg0); /* 0x015a9928 */
void gles_glDrawTexfvOES(void *arg0); /* 0x015a99e0 */
void gles_glAlphaFuncxOES(uint32_t arg0, uint32_t arg1); /* 0x015a9a24 */
void gles_glClearColorxOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015a9a38 */
void gles_glClearDepthxOES(uint32_t arg0); /* 0x015a9a4c */
void gles_glClipPlanexOES(uint32_t arg0, uint64_t arg1); /* 0x015a9a60 */
void gles_glColor4xOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015a9a74 */
void gles_glDepthRangexOES(uint32_t arg0, uint32_t arg1); /* 0x015a9a88 */
void gles_glFogxOES(uint32_t arg0, uint32_t arg1); /* 0x015a9a9c */
void gles_glFogxvOES(uint32_t arg0, uint64_t arg1); /* 0x015a9ab0 */
void gles_glFrustumxOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4, uint32_t arg5); /* 0x015a9ac4 */
void gles_glGetClipPlanexOES(uint32_t arg0, uint64_t arg1); /* 0x015a9ad8 */
void gles_glGetFixedvOES(uint32_t arg0, uint64_t arg1); /* 0x015a9aec */
void gles_glGetLightxvOES(uint32_t arg0, uint32_t arg1, uint64_t arg2); /* 0x015a9b00 */
void gles_glGetMaterialxvOES(uint32_t arg0, uint32_t arg1, uint64_t arg2); /* 0x015a9b14 */
void gles_glGetTexEnvxvOES(uint32_t arg0, uint32_t arg1, uint64_t arg2); /* 0x015a9b28 */
void gles_glGetTexParameterxvOES(uint32_t arg0, uint32_t arg1, uint64_t arg2); /* 0x015a9b3c */
void gles_glLightModelxOES(uint32_t arg0, uint32_t arg1); /* 0x015a9b50 */
void gles_glLightModelxvOES(uint32_t arg0, uint64_t arg1); /* 0x015a9b64 */
void gles_glLightxOES(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a9b78 */
void gles_glLightxvOES(uint32_t arg0, uint32_t arg1, uint64_t arg2); /* 0x015a9b8c */
void gles_glLineWidthxOES(uint32_t arg0); /* 0x015a9ba0 */
void gles_glLoadMatrixxOES(uint64_t arg0); /* 0x015a9bb4 */
void gles_glMaterialxOES(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a9bc8 */
void gles_glMaterialxvOES(uint32_t arg0, uint32_t arg1, uint64_t arg2); /* 0x015a9bdc */
void gles_glMultMatrixxOES(uint64_t arg0); /* 0x015a9bf0 */
void gles_glMultiTexCoord4xOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4); /* 0x015a9c04 */
void gles_glNormal3xOES(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a9c18 */
void gles_glOrthoxOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4, uint32_t arg5); /* 0x015a9c2c */
void gles_glPointParameterxOES(uint32_t arg0, uint32_t arg1); /* 0x015a9c40 */
void gles_glPointParameterxvOES(uint32_t arg0, uint64_t arg1); /* 0x015a9c54 */
void gles_glPointSizexOES(uint32_t arg0); /* 0x015a9c68 */
void gles_glPolygonOffsetxOES(uint32_t arg0, uint32_t arg1); /* 0x015a9c7c */
void gles_glRotatexOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015a9c90 */
void gles_glSampleCoveragexOES(uint32_t arg0, uint32_t arg1); /* 0x015a9ca4 */
void gles_glScalexOES(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a9cb8 */
void gles_glTexEnvxOES(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a9ccc */
void gles_glTexEnvxvOES(uint32_t arg0, uint32_t arg1, uint64_t arg2); /* 0x015a9ce0 */
void gles_glTexParameterxOES(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a9cf4 */
void gles_glTexParameterxvOES(uint32_t arg0, uint32_t arg1, uint64_t arg2); /* 0x015a9d08 */
void gles_glTranslatexOES(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x015a9d1c */
uint8_t gles_glIsRenderbufferOES(uint32_t arg0); /* 0x015a9d30 */
void gles_glBindRenderbufferOES(uint32_t arg0, uint32_t arg1); /* 0x015a9d98 */
void gles_glDeleteRenderbuffersOES(uint32_t arg0, void *arg1); /* 0x015a9de4 */
void gles_glGenRenderbuffersOES(uint32_t arg0, void *arg1); /* 0x015a9e30 */
void gles_glRenderbufferStorageOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015a9e7c */
void gles_glGetRenderbufferParameterivOES(uint32_t arg0, uint32_t arg1, void *arg2); /* 0x015a9f54 */
uint8_t gles_glIsFramebufferOES(uint32_t arg0); /* 0x015a9fb0 */
void gles_glBindFramebufferOES(uint32_t arg0, uint32_t arg1); /* 0x015aa018 */
void gles_glDeleteFramebuffersOES(uint32_t arg0, void *arg1); /* 0x015aa064 */
void gles_glGenFramebuffersOES(uint32_t arg0, void *arg1); /* 0x015aa0b0 */
void gles_glFramebufferRenderbufferOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x015aa164 */
void gles_glFramebufferTexture2DOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4); /* 0x015aa1c8 */
void gles_glGetFramebufferAttachmentParameterivOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, void *arg3); /* 0x015aa298 */
void gles_glGenerateMipmapOES(void); /* 0x015aa358 */
void gles_glCurrentPaletteMatrixOES(uint32_t arg0); /* 0x015aa38c */
void gles_glLoadPaletteFromModelViewMatrixOES(void); /* 0x015aa3d0 */
void gles_glMatrixIndexPointerOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, void *arg3); /* 0x015aa404 */
void gles_glWeightPointerOES(uint32_t arg0, uint32_t arg1, uint32_t arg2, void *arg3); /* 0x015aa468 */
void gles_glDepthRangefOES(float arg0, float arg1); /* 0x015aa53c */
void gles_glFrustumfOES(float arg0, float arg1, float arg2, float arg3, float arg4, float arg5); /* 0x015aa550 */
void gles_glOrthofOES(float arg0, float arg1, float arg2, float arg3, float arg4, float arg5); /* 0x015aa564 */
void gles_glClipPlanefOES(uint32_t arg0, uint64_t arg1); /* 0x015aa578 */
void gles_glGetClipPlanefOES(uint32_t arg0, uint64_t arg1); /* 0x015aa58c */
void gles_glClearDepthfOES(float arg0); /* 0x015aa5a0 */
void gles_glBindVertexArrayOES(uint32_t arg0); /* 0x015aa5b4 */
void gles_glDeleteVertexArraysOES(uint32_t arg0, void *arg1); /* 0x015aa5f8 */
void gles_glGenVertexArraysOES(uint32_t arg0, void *arg1); /* 0x015aa644 */
uint8_t gles_glIsVertexArrayOES(uint32_t arg0); /* 0x015aa690 */
void gles_glLineStippleDMP(int32_t value, uint32_t invert); /* 0x015aa75c */
void gles_fogfv(void *ctx, uint32_t pname, const float *params); /* 0x015aa7a8 */
void gles_fogxv(void *ctx, uint32_t pname, const int32_t *params); /* 0x015aa98c */
void gles_alpha_func(void *ctx, uint32_t func, float ref); /* 0x015ab4e8 */
void gles_alpha_funcx(void *ctx, uint32_t func, uint32_t value); /* 0x015ab610 */
void gles_depth_func(void *ctx, uint32_t func); /* 0x015ab658 */
void gles_logic_op(void *ctx, uint32_t op); /* 0x015ab740 */
void gles_stencil_func(void *ctx, uint32_t func, uint32_t ref, uint32_t mask); /* 0x015ab8f0 */
void gles_stencil_op(void *ctx, uint32_t sfail, uint32_t dpfail, uint32_t dppass); /* 0x015ab9f0 */
void gles_blend_func_separate(void *ctx, uint32_t src_rgb, uint32_t dst_rgb, uint32_t src_alpha, uint32_t dst_alpha); /* 0x015abb74 */
void gles_blend_equation_separate(void *ctx, uint32_t mode_rgb, uint32_t mode_alpha); /* 0x015abe50 */
void gles_scissor_apply(void *ctx); /* 0x015ac0d4 */
void gles_scissor(void *ctx, int32_t x, int32_t y, int32_t width, int32_t height); /* 0x015ac23c */
void gles_stencil_state_apply(void *ctx); /* 0x015ac5bc */
void gles_stencil_mask(void *ctx, uint32_t mask); /* 0x015ac724 */
int32_t gles_renderbuffer_storage_alloc(void *object); /* 0x015ad160 */
void gles_attachment_record_fill(void *substate, uint32_t index, struct gles_attachment_record *record, uint32_t flag); /* 0x015ad620 */
void gles_framebuffer_apply(void *ctx); /* 0x015add00 */
void gles_framebuffer_update_status(void *substate); /* 0x015ae060 */
void gles_clear_color(void *ctx, float red, float green, float blue, float alpha); /* 0x015ae42c */
void gles_blend_colorx(void *ctx, int32_t c0, int32_t c1, int32_t c2, int32_t c3); /* 0x015ae544 */
void gles_clear_depth(void *ctx, float depth); /* 0x015ae628 */
void gles_clear_depthx(void *ctx, int32_t value); /* 0x015ae734 */
void gles_clear_stencil(void *ctx, uint32_t value); /* 0x015ae77c */
void gles_window_attachment_refresh(void *ctx, void *surface, void *records); /* 0x015ae7dc */
void gles_pixel_storei(void *ctx, uint32_t pname, uint32_t value); /* 0x015af040 */
void gles_bind_renderbuffer(void *ctx, uint32_t target, uint32_t name); /* 0x015af0dc */
void gles_delete_renderbuffers(void *ctx, int32_t count, const uint32_t *names); /* 0x015af1ec */
void gles_gen_renderbuffers(void *ctx, int32_t count, uint32_t *names); /* 0x015af3cc */
void gles_renderbuffer_storage(void *ctx, uint32_t target, uint32_t format, uint32_t width, uint32_t height); /* 0x015af450 */
void gles_renderbuffer_storage_from_texture(void *ctx, uint32_t target, uint32_t format, uint32_t texture_target, uint32_t texture_name, uint32_t level); /* 0x015af6fc */
void gles_get_renderbuffer_parameteriv(void *ctx, uint32_t target, uint32_t pname, int32_t *params); /* 0x015afd20 */
uint8_t gles_is_framebuffer(void *ctx, uint32_t name); /* 0x015b0000 */
void gles_bind_framebuffer(void *ctx, uint32_t target, uint32_t name); /* 0x015b0040 */
void gles_delete_framebuffers(void *ctx, int32_t count, const uint32_t *names); /* 0x015b0158 */
void gles_gen_framebuffers(void *ctx, int32_t count, uint32_t *names); /* 0x015b0268 */
void gles_framebuffer_renderbuffer(void *ctx, uint32_t target, uint32_t attachment, uint32_t rb_target, uint32_t rb_name); /* 0x015b0320 */
void gles_framebuffer_texture_2d(void *ctx, uint32_t target, uint32_t attachment, uint32_t texture_target, uint32_t texture_name, uint32_t level); /* 0x015b0544 */
void gles_framebuffer_texture2d(void *ctx, uint32_t target); /* 0x015b0878 */
void gles_get_framebuffer_attachment_parameteriv_oes(void *ctx, uint32_t target, uint32_t attachment, uint32_t pname, uint32_t *params); /* 0x015b0910 */
void gles_framebuffer_target_error(void *ctx, uint32_t target); /* 0x015b0b24 */
void gles_clear_with_quad(void *ctx, uint32_t mask); /* 0x015b0c24 */
void gles_clear(void *ctx, uint32_t mask); /* 0x015b16c8 */
void gles_state_value_get(void *ctx, uint32_t pname, uint32_t *value, int32_t *type, int32_t *count); /* 0x015b1b1c */
void gles_get_floatv(void *ctx, uint32_t pname, float *params); /* 0x015b27e0 */
void gles_get_integerv(void *ctx, uint32_t pname, int32_t *params); /* 0x015b2908 */
void gles_get_fixedv(void *ctx, uint32_t pname, int32_t *params); /* 0x015b2a50 */
void gles_get_booleanv(void *ctx, uint32_t pname, uint8_t *params); /* 0x015b2b70 */
void gles_hint(void *ctx, uint32_t target, uint32_t mode); /* 0x015b2d30 */
void gles_default_state_commands_emit(void *state); /* 0x015b2e1c */
void gles_light_simple_flag_update(void *ctx); /* 0x015b2fb8 */
void gles_lightfv_apply(void *ctx, uint32_t light, uint32_t pname, const float *params); /* 0x015b30a8 */
void gles_lightxv_apply(void *ctx, uint32_t light, uint32_t pname, const int32_t *params); /* 0x015b3ee0 */
void gles_get_lightfv_apply(void *ctx, uint32_t light, uint32_t pname, float *out); /* 0x015b3f80 */
void gles_get_lightxv_apply(void *ctx, uint32_t light, uint32_t pname, int32_t *out); /* 0x015b41bc */
void gles_shade_model_apply(void *ctx, uint32_t mode); /* 0x015b4244 */
void gles_material_emit_commands(void *ctx, uint32_t dirty, uint8_t *block); /* 0x015b4654 */
uint32_t gles_material_diffuse_set(uint8_t *block, const float *params); /* 0x015b4948 */
uint32_t gles_material_ambient_set(uint8_t *block, const float *params); /* 0x015b4ac8 */
void gles_material_diffuse_get(const uint8_t *block, float *out); /* 0x015b4c8c */
uint32_t gles_material_specular_set(uint8_t *block, const float *params); /* 0x015b4cb0 */
void gles_material_specular_get(const uint8_t *block, float *out); /* 0x015b4ccc */
void gles_materialfv_apply(void *ctx, uint32_t face, uint32_t pname, const float *params); /* 0x015b4d74 */
void gles_materialxv_apply(void *ctx, uint32_t face, uint32_t pname, const int32_t *params); /* 0x015b4f60 */
void gles_material_emission_get(const uint8_t *block, float *out); /* 0x015b4fd4 */
void gles_get_materialfv_apply(void *ctx, uint32_t face, uint32_t pname, float *out); /* 0x015b4ff8 */
void gles_get_materialxv_apply(void *ctx, uint32_t face, uint32_t pname, int32_t *out); /* 0x015b50bc */
void gles_light_modelfv_apply(void *ctx, uint32_t pname, const float *params); /* 0x015b51d4 */
void gles_light_modelxv_apply(void *ctx, uint32_t pname, const int32_t *params); /* 0x015b526c */
void gles_matrix_multiply_rows(const float *a, const float *b, float *out); /* 0x015b5418 */
void gles_matrix_multiply_columns(const float *a, const float *b, float *out); /* 0x015b581c */
void gles_matrix_transform_vec4(const float *m, const float *v, float *out); /* 0x015b5c20 */
void gles_matrix_transform_vec3(const float *m, const float *v, float *out); /* 0x015b5d24 */
struct gles_name_node *gles_name_map_alloc(struct gles_name_map *map); /* 0x015b6398 */
struct gles_name_node *gles_name_map_find(struct gles_name_map *map, uint32_t name); /* 0x015b64a0 */
void gles_name_map_remove(struct gles_name_map *map, uint32_t name); /* 0x015b64d8 */
struct gles_name_node *gles_name_map_insert(struct gles_name_map *map, uint32_t name); /* 0x015b657c */
void gles_point_size(void *ctx, float size); /* 0x015b669c */
void gles_point_sizex(void *ctx, int32_t size); /* 0x015b6740 */
void gles_point_parameterfv(void *ctx, uint32_t pname, const float *params); /* 0x015b6788 */
void gles_point_parameterxv(void *ctx, uint32_t pname, const int32_t *params); /* 0x015b69f0 */
void gles_submit_clear_job(void *ctx, const uint64_t *block, uint32_t wait); /* 0x015b6f4c */
uint32_t gles_submit_flush_job(uint64_t handle, const void *unused, void *target, void *state, uint32_t wait); /* 0x015b7178 */
uint32_t gles_submit_surface_job(uint64_t handle, uint8_t *record, uint8_t *target, void *state, uint32_t flag); /* 0x015b7240 */
uint32_t gles_blob_tables_build(void); /* 0x015b754c */
void gles_blob_tables_free(void); /* 0x015b7a30 */
uint32_t gles_state_init(void *state); /* 0x015b7da8 */
void gles_state_release(void *state); /* 0x015b8610 */
void gles_viewport_update(void *context, void *state, void *surface, void *surface_b, uint32_t attachment_changed); /* 0x015b86d0 */
void gles_emit_full_state(void *state); /* 0x015b8ae4 */
void gles_flush_dirty_state(void *state); /* 0x015b9874 */
uint32_t gles_query_capability_enabled(void *ctx, uint32_t capability); /* 0x015b9ac0 */
void gles_set_slot_value_emit_commands(void *state, int32_t slot, uint32_t value); /* 0x015b9e24 */
uint32_t gles_read_tex_parameter(void *ctx, uint32_t target, uint32_t pname, uint32_t *out); /* 0x015ba260 */
uint8_t gles_get_tex_env_value(void *ctx, uint32_t target, uint32_t pname, void *out); /* 0x015ba4d0 */
uint8_t gles_draw_attachment_conflict(void *ctx); /* 0x015bd974 */
uint8_t gles_draw_format_incomplete(void *ctx); /* 0x015bda48 */
void gles_texture_release_buffers(uint8_t *record); /* 0x015be384 */
void gles_active_texture(void *ctx, uint32_t texture); /* 0x015be430 */
void gles_client_active_texture(void *ctx, uint32_t texture); /* 0x015be464 */
void gles_gen_textures(void *ctx, int32_t n, uint32_t *textures); /* 0x015be498 */
void gles_delete_textures(void *ctx, int32_t n, const uint32_t *textures); /* 0x015be51c */
void gles_bind_texture(void *ctx, uint32_t target, uint32_t name); /* 0x015be6e4 */
uint8_t gles_texture_name_in_use(void *ctx, uint32_t name); /* 0x015be870 */
void gles_tex_parameter_set(void *ctx, uint32_t target, uint32_t pname, const int32_t *int_params, const float *float_params); /* 0x015c0b30 */
void gles_tex_parameterxv(void *ctx, uint32_t target, uint32_t pname, const int32_t *params); /* 0x015c1858 */
void gles_get_tex_parameterfv(void *ctx, uint32_t target, uint32_t pname, void *out); /* 0x015c1948 */
void gles_get_tex_parameteriv(void *ctx, uint32_t target, uint32_t pname, void *out); /* 0x015c19cc */
void gles_get_tex_parameterxv(void *ctx, uint32_t target, uint32_t pname, void *out); /* 0x015c1a44 */
void gles_tex_env_apply(void *ctx, uint32_t target, uint32_t pname, const int32_t *int_params, const float *float_params); /* 0x015c1cb8 */
void gles_tex_envxv(void *ctx, uint32_t target, uint32_t pname, const int32_t *params); /* 0x015c2c40 */
void gles_get_tex_envfv(void *ctx, uint32_t target, uint32_t pname, void *out); /* 0x015c2da4 */
void gles_get_tex_enviv(void *ctx, uint32_t target, uint32_t pname, void *out); /* 0x015c2e04 */
void gles_get_tex_envxv(void *ctx, uint32_t target, uint32_t pname, void *out); /* 0x015c2e84 */
void gles_generate_mipmap_apply(void *ctx); /* 0x015c2f04 */
void gles_draw_texf_oes(void *ctx, float x, float y, float z, float width, float height); /* 0x015c2ffc */
void gles_draw_texs_oes(void *ctx, int16_t x, int16_t y, int16_t z, int16_t width, int16_t height); /* 0x015c38b0 */
void gles_draw_texi_oes(void *ctx, int32_t x, int32_t y, int32_t z, int32_t width, int32_t height); /* 0x015c38f4 */
void gles_draw_texx_oes(void *ctx, int32_t x, int32_t y, int32_t z, int32_t width, int32_t height); /* 0x015c3924 */
void gles_draw_texsv_oes(void *ctx, const int16_t *coords); /* 0x015c3a3c */
void gles_draw_texiv_oes(void *ctx, const int32_t *coords); /* 0x015c3a80 */
void gles_draw_texxv_oes(void *ctx, const int32_t *coords); /* 0x015c3ac4 */
void gles_draw_texfv_oes(void *ctx, const float *coords); /* 0x015c3bf0 */
void gles_clip_planef(void *ctx, uint32_t plane, const float *equation); /* 0x015c4140 */
void gles_clip_planex(void *ctx, uint32_t plane, const int32_t *equation); /* 0x015c4308 */
void gles_get_clip_planef(void *ctx, uint32_t plane, float *equation); /* 0x015c4374 */
void gles_get_clip_planex(void *ctx, uint32_t plane, int32_t *equation); /* 0x015c43bc */
void gles_matrix_mode(void *ctx, uint32_t mode); /* 0x015c4408 */
void gles_pop_matrix(void *ctx); /* 0x015c4444 */
void gles_push_matrix(void *ctx); /* 0x015c453c */
void gles_load_matrixf(void *ctx, const float *m); /* 0x015c4664 */
void gles_load_matrixx(void *ctx, const int32_t *m); /* 0x015c4848 */
void gles_mult_matrixf(void *ctx, const float *m); /* 0x015c48b4 */
void gles_mult_frustum(void *ctx, float left, float right, float bottom, float top, float near_value, float far_value); /* 0x015c4a10 */
void gles_frustumx(void *ctx, int32_t left, int32_t right, int32_t bottom, int32_t top, int32_t near_value, int32_t far_value); /* 0x015c4ad4 */
void gles_mult_matrixx(void *ctx, const int32_t *m); /* 0x015c4c20 */
void gles_rotatef(void *ctx, float angle, float x, float y, float z); /* 0x015c4e8c */
void gles_rotatex(void *ctx, int32_t angle, int32_t x, int32_t y, int32_t z); /* 0x015c4ffc */
void gles_scalex(void *ctx, int32_t x, int32_t y, int32_t z); /* 0x015c513c */
void gles_mult_translate(void *ctx, float x, float y, float z); /* 0x015c51ec */
void gles_current_palette_matrix_oes(void *ctx, uint32_t index); /* 0x015c52e8 */
void gles_load_palette_from_model_view_matrix_oes(void *ctx); /* 0x015c5314 */
void gles_polygon_offsetf(void *ctx, float factor, float units); /* 0x015c5730 */
void gles_polygon_offsetx(void *ctx, int32_t factor, int32_t units); /* 0x015c5760 */
void gles_depth_rangef(void *ctx, float near_value, float far_value); /* 0x015c57dc */
void gles_depth_rangex(void *ctx, int32_t near_value, int32_t far_value); /* 0x015c5850 */
void gles_cull_face(void *ctx, uint32_t mode); /* 0x015c58fc */
void gles_front_face(void *ctx, uint32_t mode); /* 0x015c59f4 */
void gles_viewport(void *ctx, int32_t x, int32_t y, int32_t width, int32_t height); /* 0x015c5adc */
void gles_vertex_array_slot_set(void *ctx, uint32_t size, uint32_t type, uint32_t stride, uint64_t pointer, int32_t slot_index); /* 0x015c8f74 */
void gles_matrix_index_format_apply(void *ctx); /* 0x015c9154 */
void gles_vertex_array_emit_commands(uint8_t *state, uint8_t *names); /* 0x015c91bc */
void gles_vertex_pointer(void *ctx, int32_t size, uint32_t type, int32_t stride, void *pointer); /* 0x015c9654 */
void gles_color_pointer(void *ctx, int32_t size, uint32_t type, int32_t stride, void *pointer); /* 0x015c96b0 */
void gles_normal_pointer(void *ctx, uint32_t type, int32_t stride, void *pointer); /* 0x015c9728 */
void gles_tex_coord_pointer(void *ctx, int32_t size, uint32_t type, int32_t stride, void *pointer); /* 0x015c9788 */
void gles_point_size_pointer_oes(void *ctx, uint32_t type, int32_t stride, void *pointer); /* 0x015c97ec */
void gles_matrix_index_pointer_oes(void *ctx, int32_t size, uint32_t type, int32_t stride, void *pointer); /* 0x015c9844 */
void gles_weight_pointer_oes(void *ctx, int32_t size, uint32_t type, int32_t stride, void *pointer); /* 0x015c98c8 */
void gles_get_pointerv(void *ctx, uint32_t pname, void **params); /* 0x015c9940 */
void gles_current_attribute_set(void *ctx, int32_t index, float x, float y, float z, float w); /* 0x015c9a04 */
void gles_color4x(void *ctx, uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha); /* 0x015c9c3c */
void gles_point_size_current_attribute(void *ctx, float size); /* 0x015c9d24 */
void gles_current_point_sizex(void *ctx, uint32_t size); /* 0x015c9d5c */
void gles_multi_tex_coord4x(void *ctx, uint32_t target, uint32_t s, uint32_t t, uint32_t r, uint32_t q); /* 0x015c9dc8 */
void gles_normal3x(void *ctx, int32_t nx, int32_t ny, int32_t nz); /* 0x015c9eb4 */
void gles_bind_buffer(void *ctx, uint32_t target, uint32_t buffer); /* 0x015c9f80 */
void gles_delete_buffers(void *ctx, int32_t n, const uint32_t *buffers); /* 0x015ca0cc */
void gles_gen_buffers(void *ctx, int32_t n, uint32_t *buffers); /* 0x015ca234 */
_Bool gles_is_buffer(void *ctx, uint32_t name); /* 0x015ca2c0 */
void gles_get_buffer_parameteriv(void *ctx, uint32_t target, uint32_t pname, uint32_t *params); /* 0x015ca5c0 */
void gles_bind_vertex_array(void *ctx, uint32_t name); /* 0x015cab50 */
void gles_delete_vertex_arrays(void *ctx, int32_t n, const uint32_t *arrays); /* 0x015cace4 */
void gles_gen_vertex_arrays(void *ctx, int32_t n, uint32_t *arrays); /* 0x015cadbc */
_Bool gles_is_vertex_array(void *ctx, uint32_t name); /* 0x015cae48 */
uint64_t graphics_context_get_forward(void); /* 0x015cb9e4 */
uint64_t eglGetDisplay(uint32_t arg0); /* 0x015cd708 */
uint32_t eglGetError(void); /* 0x015cd830 */
uint32_t eglQueryAPI(void); /* 0x015cfa0c */
uint32_t eglDestroyContext(uint64_t arg0, uint64_t arg1); /* 0x015d1688 */
uint32_t graphics_object_attribute_get(uint64_t unused, uint64_t object_address, uint32_t attribute, uint32_t *out); /* 0x015d47b8 */
uint32_t eglQueryNativePixmapNV(uint64_t arg0, uint64_t arg1, uint64_t arg2); /* 0x015d4d8c */
void graphics_initialize_fixed_heap_pool(void); /* 0x015d4f50 */
void graphics_initialize_heap(void); /* 0x015d50b4 */
uint64_t graphics_heap_physical_to_virtual(uint64_t address); /* 0x015d5878 */
uint64_t graphics_heap_virtual_to_physical(uint64_t address); /* 0x015d58ec */
uint32_t graphics_attribute_apply(uint32_t domain, uint8_t *parent, uint64_t handle, const uint32_t *attributes); /* 0x015db42c */
uint32_t graphics_attribute_apply_child_only(uint32_t domain, uint8_t *parent, uint64_t handle, const uint32_t *attributes); /* 0x015db6d8 */
int32_t graphics_object_unref(uint32_t domain, int16_t *object); /* 0x015dbef4 */
void gles_assert_noop(const char *expression, const char *file, uint32_t line); /* 0x015dca88 */
void *graphics_alloc_or_hang(uint32_t size); /* 0x015dcc34 */
int64_t strncmp_size32(const char *left, const char *right, uint32_t size); /* 0x015dcce8 */
uint8_t *memset_size32(uint8_t *destination, uint8_t value, uint32_t size); /* 0x015dcd00 */
void *memcpy_size32(void *destination, const void *source, uint32_t size); /* 0x015dcd18 */
int32_t memcmp_size32(const void *left, const void *right, uint32_t size); /* 0x015dcd30 */
void *memmove_size32(void *destination, const void *source, uint32_t size); /* 0x015dcd48 */
char *strncat_size32(char *destination, const char *source, uint32_t size); /* 0x015dcd60 */
char *strncpy_size32(char *destination, const char *source, uint32_t size); /* 0x015dcd78 */
_Bool graphics_payload_submit(const void *items, uint32_t count); /* 0x015ddf08 */
uint32_t graphics_register_read_lanes(uint32_t offset, uint32_t lanes); /* 0x015de4a0 */
void graphics_register_write_lanes(uint32_t offset, uint32_t value, uint32_t lanes); /* 0x015de4e4 */
uint32_t graphics_event_semaphore_wait(void); /* 0x015de67c */
void graphics_service_payload_messages(void); /* 0x015dee64 */
int32_t graphics_start_event_tasks(void); /* 0x015df018 */
int32_t graphics_payload_create(void); /* 0x015df0e4 */
void graphics_payload_release(void); /* 0x015df1b4 */
int32_t graphics_payload_enqueue(const uint8_t *items, uint32_t count); /* 0x015df1e0 */
double libm_exp(double x); /* 0x015df8b8 */
double libm_log(double x); /* 0x015dfa28 */
double libm_errno_return_f64(int32_t err, double value); /* 0x015dfbe8 */
double libm_pow_underflow(int32_t negative); /* 0x015dfc38 */
double libm_pow_overflow(int32_t negative); /* 0x015dfc58 */
double libm_pow_divide_by_zero(int32_t negative); /* 0x015dfc68 */
double libm_pow_invalid(double x); /* 0x015dfc88 */
double libm_pow_check_underflow(double result); /* 0x015dfca8 */
double libm_pow_check_overflow(double result); /* 0x015dfcc0 */
double libm_pow(double x, double y); /* 0x015dfce0 */
double libm_ceil(double x); /* 0x015e0130 */
double libm_cos(double x); /* 0x015e0138 */
float libm_ceilf(float x); /* 0x015e01e0 */
float libm_fabsf(float x); /* 0x015e01e8 */
float libm_floorf(float x); /* 0x015e01f0 */
float libm_logf(float x); /* 0x015e01f8 */
double libm_floor(double x); /* 0x015e02e0 */
float libm_powf(float x, float y); /* 0x015e02e8 */
double libm_round(double x); /* 0x015e0608 */
double libm_sin(double x); /* 0x015e0610 */
double libm_tan(double x); /* 0x015e06c0 */
double libm_acos(double x); /* 0x015e0730 */
float libm_acosf(float x); /* 0x015e0818 */
double libm_sqrt(double x); /* 0x015e09c8 */
float libm_sqrtf_core(float x); /* 0x015e1250 */
double libm_sqrt_core(double x); /* 0x015e1550 */
double libm_kernel_cos(double x, double y); /* 0x015e1558 */
double libm_kernel_sin(double x, double y, int32_t iy); /* 0x015e1ec8 */
float libm_expf_underflow(int32_t negative); /* 0x015e21a0 */
float libm_expf_denormal(int32_t negative); /* 0x015e21a8 */
float libm_expf_overflow(int32_t negative); /* 0x015e21b8 */
float libm_logf_divide_by_zero(int32_t negative); /* 0x015e21c0 */
float libm_logf_invalid(float x); /* 0x015e21e0 */
double libm_atan(double x); /* 0x015e2200 */
double libm_fabs(double x); /* 0x015e2420 */
double libm_scalbn(double x, int32_t n); /* 0x015e2440 */
void *libc_memcpy(void *dst, const void *src, size_t count); /* 0x015e2ec0 */
void *realloc_r(int32_t *reent, void *oldmem, uint64_t bytes); /* 0x015e3a60 */
int libc_strcmp(const char *left, const char *right); /* 0x015e4140 */
char *libc_strcpy(char *dest, const char *source); /* 0x015e4240 */
uint64_t libc_strlen(const char *text); /* 0x015e4400 */
char *libc_strncat(char *dest, const char *source, uint64_t count); /* 0x015e4540 */
int64_t libc_strncmp(const char *left, const char *right, uint64_t count); /* 0x015e461c */
char *libc_strncpy(char *dest, const char *source, uint64_t count); /* 0x015e47d8 */
void libc_free_r(void *state, void *mem); /* 0x015e8d10 */
struct runtime_limb_block *runtime_limb_block_allocate(struct runtime_reentrancy *state, int32_t size_class); /* 0x015ea520 */
uint64_t runtime_multiply_add_limbs(int64_t param_1, uint64_t *param_2, int32_t param_3, uint32_t param_4); /* 0x015ea5d0 */
int32_t runtime_count_leading_zeroes(uint32_t param_1); /* 0x015ea7e0 */
uint64_t runtime_multiply_limbs(uint64_t param_1, int64_t param_2, int64_t param_3); /* 0x015ea910 */
uint64_t runtime_power5_limbs(int64_t param_1, uint64_t *param_2, uint32_t param_3); /* 0x015eaaf0 */
int32_t runtime_compare_limbs(int64_t param_1, int64_t param_2); /* 0x015ead60 */
int64_t runtime_double_to_limbs(uint64_t param_1, int32_t *param_2, int32_t *param_3, double param_4); /* 0x015eb0e8 */
double libm_frexp(double value, int32_t *exponent); /* 0x015eb398 */
uint64_t libc_wcsnrtombs_l(struct runtime_wchar_state *state, uint8_t *dst, const uint32_t **src, uint64_t nwc, uint64_t len, struct runtime_mbstate *ps, const struct runtime_locale *locale); /* 0x015ed250 */
void *libc_calloc_r(void *state, uint64_t count, uint64_t size); /* 0x015ed768 */
char *libc_findenv_r(void *state, const char *name, int32_t *offset); /* 0x015ed800 */
void __sfp_handle_exceptions(uint32_t excepts); /* 0x015edc38 */
extern volatile uint32_t ui_record_mode; /* 0x0267c2d0 */
uint32_t libc_iswspace_l(uint32_t c, const void *locale); /* 0x029ab370 */
float libm_modff(float x, float *iptr); /* 0x029ab838 */
int32_t libc_snprintf(char *buffer, uint64_t size, const char *format, ...); /* 0x029abab8 */
size_t libc_strnlen(const unsigned char *text, size_t max_len); /* 0x029acce4 */
const unsigned char *libc_twoway_strstr(const unsigned char *h, uint64_t z, const unsigned char *n, uint64_t l); /* 0x029acea0 */
float libm_expm1f(float x); /* 0x029b02a0 */
float libm_expf(float x); /* 0x029b05a8 */
float libm_tanhf(float x); /* 0x029b0688 */
unsigned __int128 __udivti3(uint64_t numerator_low, uint64_t numerator_high, uint64_t denominator_low, uint64_t denominator_high); /* 0x029b0770 */
void aes_gen_tables(void); /* 0x029b0aa8 */
void mbedtls_aes_xts_init(struct mbedtls_aes_xts_context *ctx); /* 0x029b0d88 */
void mbedtls_aes_xts_free(struct mbedtls_aes_xts_context *ctx); /* 0x029b0dc0 */
int mbedtls_aes_setkey_enc(struct mbedtls_aes_context *ctx, const unsigned char *key, unsigned int keybits); /* 0x029b0df8 */
int mbedtls_aes_setkey_dec(struct mbedtls_aes_context *ctx, const unsigned char *key, unsigned int keybits); /* 0x029b0ec0 */
int mbedtls_aes_xts_setkey_enc(struct mbedtls_aes_xts_context *ctx, const unsigned char *key, unsigned int keybits); /* 0x029b0f68 */
int mbedtls_aes_xts_setkey_enc_part_0(struct mbedtls_aes_xts_context *ctx, const unsigned char *key, unsigned int unused, unsigned int keybits); /* 0x029b0f80 */
int mbedtls_aes_xts_setkey_dec(struct mbedtls_aes_xts_context *ctx, const unsigned char *key, unsigned int keybits); /* 0x029b0fe0 */
int mbedtls_aes_xts_setkey_dec_part_0(struct mbedtls_aes_xts_context *ctx, const unsigned char *key, unsigned int unused, unsigned int keybits); /* 0x029b0ff8 */
int mbedtls_internal_aes_encrypt(struct mbedtls_aes_context *ctx, const unsigned char input[16], unsigned char output[16]); /* 0x029b1058 */
int mbedtls_internal_aes_decrypt(struct mbedtls_aes_context *ctx, const unsigned char input[16], unsigned char output[16]); /* 0x029b1498 */
int mbedtls_aes_crypt_ecb(struct mbedtls_aes_context *ctx, int mode, const unsigned char input[16], unsigned char output[16]); /* 0x029b18e8 */
int mbedtls_aes_crypt_cbc(struct mbedtls_aes_context *ctx, int mode, size_t length, unsigned char iv[16], const unsigned char *input, unsigned char *output); /* 0x029b1900 */
int mbedtls_aes_crypt_cfb128(struct mbedtls_aes_context *ctx, int mode, size_t length, size_t *iv_off, unsigned char iv[16], const unsigned char *input, unsigned char *output); /* 0x029b1c80 */
int mbedtls_aes_crypt_ofb(struct mbedtls_aes_context *ctx, size_t length, size_t *iv_off, unsigned char iv[16], const unsigned char *input, unsigned char *output); /* 0x029b1e98 */
int mbedtls_aes_crypt_ctr(struct mbedtls_aes_context *ctx, size_t length, size_t *nc_off, unsigned char nonce_counter[16], unsigned char stream_block[16], const unsigned char *input, unsigned char *output); /* 0x029b1f54 */
int mbedtls_aesce_crypt_ecb(struct mbedtls_aes_context *ctx, int mode, const unsigned char input[16], unsigned char output[16]); /* 0x029b20e0 */
void mbedtls_aesce_inverse_key(unsigned char *invkey, const unsigned char *fwdkey, int nr); /* 0x029b2370 */
int mbedtls_aesce_setkey_enc(unsigned char *rk, const unsigned char *key, size_t bits); /* 0x029b23e0 */
void mbedtls_aesce_gcm_mult(unsigned char c[16], const unsigned char a[16], const unsigned char b[16]); /* 0x029b2560 */
void aria_rot128(uint32_t r[4], const uint32_t a[4], const uint32_t b[4], uint8_t n); /* 0x029b25d0 */
void aria_fo_xor(uint32_t r[4], const uint32_t p[4], const uint32_t k[4], const uint32_t x[4]); /* 0x029b2638 */
int mbedtls_aria_setkey_enc(struct mbedtls_aria_context *ctx, const unsigned char *key, unsigned int keybits); /* 0x029b2810 */
int mbedtls_aria_setkey_dec(struct mbedtls_aria_context *ctx, const unsigned char *key, unsigned int keybits); /* 0x029b2b5c */
int asn1_get_sequence_of_cb(void *ctx, int tag, unsigned char *start, size_t len); /* 0x029b3310 */
int mbedtls_asn1_get_len(unsigned char **p, const unsigned char *end, size_t *len); /* 0x029b3390 */
int asn1_get_tagged_int(unsigned char **p, const unsigned char *end, int tag, int *val); /* 0x029b3448 */
int mbedtls_asn1_get_int(unsigned char **p, const unsigned char *end, int *val); /* 0x029b3608 */
int mbedtls_asn1_get_mpi(unsigned char **p, const unsigned char *end, struct mbedtls_mpi *X); /* 0x029b3628 */
int mbedtls_asn1_traverse_sequence_of(unsigned char **p, const unsigned char *end, unsigned char tag_must_mask, unsigned char tag_must_val, unsigned char tag_may_mask, unsigned char tag_may_val, int (*cb)(void *ctx, int tag, unsigned char *start, size_t len), void *ctx); /* 0x029b3768 */
int mbedtls_asn1_get_bitstring_null(unsigned char **p, const unsigned char *end, size_t *len); /* 0x029b38f8 */
void mbedtls_asn1_sequence_free(struct mbedtls_asn1_sequence *seq); /* 0x029b3978 */
int mbedtls_asn1_get_sequence_of(unsigned char **p, const unsigned char *end, struct mbedtls_asn1_sequence *cur, int tag); /* 0x029b39b0 */
int mbedtls_asn1_get_alg(unsigned char **p, const unsigned char *end, struct mbedtls_asn1_buf *alg, struct mbedtls_asn1_buf *params); /* 0x029b39f0 */
int mbedtls_asn1_get_alg_null(unsigned char **p, const unsigned char *end, struct mbedtls_asn1_buf *alg); /* 0x029b3b28 */
void mbedtls_asn1_free_named_data_list(struct mbedtls_asn1_named_data **head); /* 0x029b3bb8 */
const struct mbedtls_asn1_named_data *mbedtls_asn1_find_named_data(const struct mbedtls_asn1_named_data *list, const char *oid, size_t len); /* 0x029b3c40 */
int mbedtls_asn1_write_len(unsigned char **p, const unsigned char *start, size_t len); /* 0x029b3ca0 */
int mbedtls_asn1_write_len_and_tag(unsigned char **p, const unsigned char *start, size_t len, unsigned char tag); /* 0x029b3d40 */
int asn1_write_tagged_int(unsigned char **p, const unsigned char *start, int val, int tag); /* 0x029b3d98 */
int mbedtls_asn1_write_tag(unsigned char **p, const unsigned char *start, unsigned char tag); /* 0x029b3e08 */
int mbedtls_asn1_write_raw_buffer(unsigned char **p, const unsigned char *start, const unsigned char *buf, size_t size); /* 0x029b3e38 */
int mbedtls_asn1_write_mpi(unsigned char **p, const unsigned char *start, const struct mbedtls_mpi *X); /* 0x029b3e90 */
int mbedtls_asn1_write_oid(unsigned char **p, const unsigned char *start, const char *oid, size_t oid_len); /* 0x029b3f88 */
int mbedtls_asn1_write_algorithm_identifier_ext(unsigned char **p, const unsigned char *start, const char *oid, size_t oid_len, size_t par_len, int has_par); /* 0x029b401c */
int mbedtls_asn1_write_int(unsigned char **p, const unsigned char *start, int val); /* 0x029b40f0 */
int mbedtls_asn1_write_octet_string(unsigned char **p, const unsigned char *start, const unsigned char *buf, size_t size); /* 0x029b42f0 */
struct mbedtls_asn1_named_data *mbedtls_asn1_store_named_data(struct mbedtls_asn1_named_data **head, const char *oid, size_t oid_len, const unsigned char *val, size_t val_len); /* 0x029b4384 */
unsigned char mbedtls_ct_base64_enc_char(unsigned char value); /* 0x029b4510 */
signed char mbedtls_ct_base64_dec_value(unsigned char c); /* 0x029b45e0 */
int mbedtls_base64_encode(unsigned char *dst, size_t dlen, size_t *olen, const unsigned char *src, size_t slen); /* 0x029b46c8 */
int mbedtls_base64_decode(unsigned char *dst, size_t dlen, size_t *olen, const unsigned char *src, size_t slen); /* 0x029b4870 */
int mbedtls_mpi_lt_mpi_ct(const struct mbedtls_mpi *X, const struct mbedtls_mpi *Y, unsigned *ret); /* 0x029b4abc */
void mbedtls_mpi_free(struct mbedtls_mpi *X); /* 0x029b4b80 */
int mbedtls_mpi_grow(struct mbedtls_mpi *X, size_t nblimbs); /* 0x029b4bc8 */
int mbedtls_mpi_safe_cond_assign(struct mbedtls_mpi *X, const struct mbedtls_mpi *Y, unsigned char assign); /* 0x029b4c78 */
int mbedtls_mpi_safe_cond_swap(struct mbedtls_mpi *X, struct mbedtls_mpi *Y, unsigned char swap); /* 0x029b4d58 */
int mbedtls_mpi_resize_clear(struct mbedtls_mpi *X, size_t limbs); /* 0x029b4e40 */
int mbedtls_mpi_shrink(struct mbedtls_mpi *X, size_t nblimbs); /* 0x029b4eb8 */
int mbedtls_mpi_copy(struct mbedtls_mpi *X, const struct mbedtls_mpi *Y); /* 0x029b4fd8 */
int mbedtls_mpi_lset(struct mbedtls_mpi *X, int64_t z); /* 0x029b5120 */
int mbedtls_mpi_get_bit(const struct mbedtls_mpi *X, size_t pos); /* 0x029b5190 */
int mbedtls_mpi_set_bit(struct mbedtls_mpi *X, size_t pos, unsigned char val); /* 0x029b51c0 */
size_t mbedtls_mpi_lsb(const struct mbedtls_mpi *X); /* 0x029b5268 */
int mbedtls_mpi_read_binary_le(struct mbedtls_mpi *X, const unsigned char *buf, size_t buflen); /* 0x029b52f0 */
int mbedtls_mpi_read_binary(struct mbedtls_mpi *X, const unsigned char *buf, size_t buflen); /* 0x029b5350 */
int mbedtls_mpi_write_binary_le(const struct mbedtls_mpi *X, unsigned char *buf, size_t buflen); /* 0x029b53b0 */
int mbedtls_mpi_write_binary(const struct mbedtls_mpi *X, unsigned char *buf, size_t buflen); /* 0x029b53c8 */
int mbedtls_mpi_shift_l(struct mbedtls_mpi *X, size_t count); /* 0x029b53e0 */
int mbedtls_mpi_shift_r(struct mbedtls_mpi *X, size_t count); /* 0x029b5450 */
int mbedtls_mpi_cmp_abs(const struct mbedtls_mpi *X, const struct mbedtls_mpi *Y); /* 0x029b5488 */
int mbedtls_mpi_cmp_mpi(const struct mbedtls_mpi *X, const struct mbedtls_mpi *Y); /* 0x029b5548 */
int mbedtls_mpi_cmp_int(const struct mbedtls_mpi *X, int64_t z); /* 0x029b5638 */
int mbedtls_mpi_add_abs(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029b5680 */
int mbedtls_mpi_sub_abs(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029b5788 */
int add_sub_mpi(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B, int flip_B); /* 0x029b58e0 */
int mbedtls_mpi_add_int(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, int64_t b); /* 0x029b59b8 */
int mbedtls_mpi_sub_int(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, int64_t b); /* 0x029b5a00 */
int mbedtls_mpi_mul_mpi(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029b5a48 */
int mbedtls_mpi_mul_int(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, uint64_t b); /* 0x029b5be8 */
int mbedtls_mpi_read_string(struct mbedtls_mpi *X, int radix, const char *s); /* 0x029b5cc0 */
int mbedtls_mpi_div_mpi(struct mbedtls_mpi *Q, struct mbedtls_mpi *R, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029b5f40 */
int mbedtls_mpi_div_int(struct mbedtls_mpi *Q, struct mbedtls_mpi *R, const struct mbedtls_mpi *A, int64_t b); /* 0x029b6528 */
int mbedtls_mpi_mod_mpi(struct mbedtls_mpi *R, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029b6570 */
int mbedtls_mpi_exp_mod_optionally_safe(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *E, int E_public, const struct mbedtls_mpi *N, struct mbedtls_mpi *prec_RR); /* 0x029b6678 */
int mbedtls_mpi_mod_int(uint64_t *r, const struct mbedtls_mpi *A, int64_t b); /* 0x029b69d0 */
int mbedtls_mpi_write_string(const struct mbedtls_mpi *X, int radix, char *buf, size_t buflen, size_t *olen); /* 0x029b6a80 */
int mpi_check_small_factors_part_0(const struct mbedtls_mpi *X); /* 0x029b6d30 */
int mbedtls_mpi_gcd(struct mbedtls_mpi *G, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029b6dd0 */
int mbedtls_mpi_fill_random(struct mbedtls_mpi *X, size_t size, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029b70c0 */
int mpi_miller_rabin(const struct mbedtls_mpi *X, size_t rounds, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029b7130 */
int mbedtls_mpi_random(struct mbedtls_mpi *X, int64_t min, const struct mbedtls_mpi *N, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029b7500 */
int mbedtls_mpi_inv_mod(struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *N); /* 0x029b75a0 */
int mbedtls_mpi_is_prime_ext(const struct mbedtls_mpi *X, int rounds, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029b7b08 */
int mbedtls_mpi_gen_prime(struct mbedtls_mpi *X, size_t nbits, int flags, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029b7bd8 */
void mbedtls_mpi_core_bigendian_to_host(uint64_t *A, size_t A_limbs); /* 0x029b7fa0 */
size_t mbedtls_mpi_core_bitlen(const uint64_t *A, size_t A_limbs); /* 0x029b8008 */
size_t mbedtls_mpi_core_uint_le_mpi(uint64_t min, const uint64_t *A, size_t A_limbs); /* 0x029b8078 */
size_t mbedtls_mpi_core_lt_ct(const uint64_t *A, const uint64_t *B, size_t limbs); /* 0x029b80d8 */
void mbedtls_mpi_core_cond_assign(uint64_t *X, const uint64_t *A, size_t limbs, size_t assign); /* 0x029b8158 */
void mbedtls_mpi_core_cond_swap(uint64_t *X, uint64_t *Y, size_t limbs, size_t swap); /* 0x029b8198 */
int mbedtls_mpi_core_read_le(uint64_t *X, size_t X_limbs, const unsigned char *input, size_t input_length); /* 0x029b81f8 */
int mbedtls_mpi_core_read_be(uint64_t *X, size_t X_limbs, const unsigned char *input, size_t input_length); /* 0x029b8288 */
int mbedtls_mpi_core_write_le(const uint64_t *A, size_t A_limbs, unsigned char *output, size_t output_length); /* 0x029b8330 */
int mbedtls_mpi_core_write_be(const uint64_t *X, size_t X_limbs, unsigned char *output, size_t output_length); /* 0x029b8400 */
void mbedtls_mpi_core_shift_r(uint64_t *X, size_t limbs, size_t count); /* 0x029b84e8 */
void mbedtls_mpi_core_shift_l(uint64_t *X, size_t limbs, size_t count); /* 0x029b85b0 */
uint64_t mbedtls_mpi_core_add(uint64_t *X, const uint64_t *A, const uint64_t *B, size_t limbs); /* 0x029b8650 */
uint64_t mbedtls_mpi_core_sub(uint64_t *X, const uint64_t *A, const uint64_t *B, size_t limbs); /* 0x029b86f0 */
uint64_t mbedtls_mpi_core_mla(uint64_t *d, size_t d_len, const uint64_t *s, size_t s_len, uint64_t b); /* 0x029b8738 */
void mbedtls_mpi_core_mul(uint64_t *X, const uint64_t *A, size_t A_limbs, const uint64_t *B, size_t B_limbs); /* 0x029b88f8 */
uint64_t mbedtls_mpi_core_montmul_init(const uint64_t *N); /* 0x029b8978 */
void mbedtls_mpi_core_montmul(uint64_t *X, const uint64_t *A, const uint64_t *B, size_t B_limbs, const uint64_t *N, size_t AN_limbs, uint64_t mm, uint64_t *T); /* 0x029b89b0 */
void mbedtls_mpi_core_exp_mod_optionally_safe(uint64_t *X, const uint64_t *A, const uint64_t *N, size_t AN_limbs, const uint64_t *E, size_t E_limbs, int E_public, const uint64_t *RR, uint64_t *T); /* 0x029b8ae0 */
int mbedtls_mpi_core_get_mont_r2_unsafe(struct mbedtls_mpi *X, const struct mbedtls_mpi *N); /* 0x029b8e20 */
int mbedtls_mpi_core_fill_random(uint64_t *X, size_t X_limbs, size_t n_bytes, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029b8e88 */
int mbedtls_mpi_core_random(uint64_t *X, uint64_t min, const uint64_t *N, size_t limbs, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029b8f58 */
void mbedtls_mpi_core_exp_mod(uint64_t *X, const uint64_t *A, const uint64_t *N, size_t AN_limbs, const uint64_t *E, size_t E_limbs, const uint64_t *RR, uint64_t *T); /* 0x029b9098 */
void mbedtls_mpi_core_exp_mod_unsafe(uint64_t *X, const uint64_t *A, const uint64_t *N, size_t AN_limbs, const uint64_t *E, size_t E_limbs, const uint64_t *RR, uint64_t *T); /* 0x029b90c0 */
uint64_t mbedtls_mpi_core_sub_int(uint64_t *X, const uint64_t *A, uint64_t c, size_t limbs); /* 0x029b90f0 */
size_t mbedtls_mpi_core_check_zero_ct(const uint64_t *A, size_t limbs); /* 0x029b9128 */
void mbedtls_mpi_core_from_mont_rep(uint64_t *X, const uint64_t *A, const uint64_t *N, size_t AN_limbs, uint64_t mm, uint64_t *T); /* 0x029b9190 */
void camellia_feistel(const uint32_t x[2], const uint32_t k[2], uint32_t z[2]); /* 0x029b91c0 */
int mbedtls_camellia_setkey_enc(struct mbedtls_camellia_context *ctx, const unsigned char *key, unsigned int keybits); /* 0x029b9290 */
int mbedtls_camellia_setkey_dec(struct mbedtls_camellia_context *ctx, const unsigned char *key, unsigned int keybits); /* 0x029b991c */
int mbedtls_camellia_crypt_ecb(struct mbedtls_camellia_context *ctx, int mode, const unsigned char input[16], unsigned char output[16]); /* 0x029b9a20 */
int mbedtls_camellia_crypt_cbc(struct mbedtls_camellia_context *ctx, int mode, size_t length, unsigned char iv[16], const unsigned char *input, unsigned char *output); /* 0x029b9bb0 */
int mbedtls_camellia_crypt_cfb128(struct mbedtls_camellia_context *ctx, int mode, size_t length, size_t *iv_off, unsigned char iv[16], const unsigned char *input, unsigned char *output); /* 0x029b9cb8 */
int ccm_calculate_first_block_if_ready(struct mbedtls_ccm_context *ctx); /* 0x029b9eb0 */
int mbedtls_ccm_crypt(struct mbedtls_ccm_context *ctx, size_t offset, size_t use_len, const unsigned char *input, unsigned char *output); /* 0x029b9fb0 */
int mbedtls_ccm_setkey(struct mbedtls_ccm_context *ctx, int cipher, const unsigned char *key, unsigned int keybits); /* 0x029ba0f0 */
int mbedtls_ccm_starts(struct mbedtls_ccm_context *ctx, int mode, const unsigned char *iv, size_t iv_len); /* 0x029ba1c0 */
int mbedtls_ccm_set_lengths(struct mbedtls_ccm_context *ctx, size_t total_ad_len, size_t plaintext_len, size_t tag_len); /* 0x029ba270 */
int mbedtls_ccm_update_ad(struct mbedtls_ccm_context *ctx, const unsigned char *add, size_t add_len); /* 0x029ba2b8 */
int mbedtls_ccm_update(struct mbedtls_ccm_context *ctx, const unsigned char *input, size_t input_len, unsigned char *output, size_t output_size, size_t *output_len); /* 0x029ba4b0 */
int mbedtls_ccm_finish(struct mbedtls_ccm_context *ctx, unsigned char *tag, size_t tag_len); /* 0x029ba7a0 */
int ccm_auth_crypt(struct mbedtls_ccm_context *ctx, int mode, size_t length, const unsigned char *iv, size_t iv_len, const unsigned char *add, size_t add_len, const unsigned char *input, unsigned char *output, unsigned char *tag, size_t tag_len); /* 0x029ba890 */
int mbedtls_ccm_encrypt_and_tag(struct mbedtls_ccm_context *ctx, size_t length, const unsigned char *iv, size_t iv_len, const unsigned char *add, size_t add_len, const unsigned char *input, unsigned char *output, unsigned char *tag, size_t tag_len); /* 0x029ba990 */
int mbedtls_ccm_star_auth_decrypt(struct mbedtls_ccm_context *ctx, size_t length, const unsigned char *iv, size_t iv_len, const unsigned char *add, size_t add_len, const unsigned char *input, unsigned char *output, const unsigned char *tag, size_t tag_len); /* 0x029ba9e8 */
void chacha20_block(const uint32_t initial_state[16], unsigned char keystream[64]); /* 0x029bab18 */
void mbedtls_chacha20_init(struct mbedtls_chacha20_context *ctx); /* 0x029bae08 */
int mbedtls_chacha20_setkey(struct mbedtls_chacha20_context *ctx, const unsigned char key[32]); /* 0x029bae50 */
int mbedtls_chacha20_starts(struct mbedtls_chacha20_context *ctx, const unsigned char nonce[12], uint32_t counter); /* 0x029baec0 */
int mbedtls_chacha20_update(struct mbedtls_chacha20_context *ctx, size_t size, const unsigned char *input, unsigned char *output); /* 0x029baf18 */
int mbedtls_chacha20_crypt(const unsigned char key[32], const unsigned char nonce[12], uint32_t counter, size_t data_len, const unsigned char *input, unsigned char *output); /* 0x029bb0c4 */
int chachapoly_pad_aad(struct mbedtls_chachapoly_context *ctx); /* 0x029bb190 */
void mbedtls_chachapoly_init(struct mbedtls_chachapoly_context *ctx); /* 0x029bb1d8 */
int mbedtls_chachapoly_update(struct mbedtls_chachapoly_context *ctx, size_t len, const unsigned char *input, unsigned char *output); /* 0x029bb338 */
int mbedtls_chachapoly_finish(struct mbedtls_chachapoly_context *ctx, unsigned char mac[16]); /* 0x029bb418 */
int mbedtls_chachapoly_encrypt_and_tag(struct mbedtls_chachapoly_context *ctx, size_t length, const unsigned char nonce[12], const unsigned char *aad, size_t aad_len, const unsigned char *input, unsigned char *output, unsigned char tag[16]); /* 0x029bb4f8 */
int mbedtls_chachapoly_auth_decrypt(struct mbedtls_chachapoly_context *ctx, size_t length, const unsigned char nonce[12], const unsigned char *aad, size_t aad_len, const unsigned char tag[16], const unsigned char *input, unsigned char *output); /* 0x029bb5c0 */
const struct mbedtls_cipher_info_t *mbedtls_cipher_info_from_type(const int cipher_type); /* 0x029bba90 */
const struct mbedtls_cipher_info_t *mbedtls_cipher_info_from_string(const char *cipher_name); /* 0x029bbac0 */
void mbedtls_cipher_free(struct mbedtls_cipher_context_t *ctx); /* 0x029bbba8 */
int mbedtls_cipher_setup(struct mbedtls_cipher_context_t *ctx, const struct mbedtls_cipher_info_t *cipher_info); /* 0x029bbc10 */
int mbedtls_cipher_set_iv(struct mbedtls_cipher_context_t *ctx, const unsigned char *iv, size_t iv_len); /* 0x029bbd18 */
int mbedtls_cipher_update(struct mbedtls_cipher_context_t *ctx, const unsigned char *input, size_t ilen, unsigned char *output, size_t *olen); /* 0x029bbf80 */
int mbedtls_cipher_finish(struct mbedtls_cipher_context_t *ctx, unsigned char *output, size_t *olen); /* 0x029bc420 */
int mbedtls_cipher_check_tag(struct mbedtls_cipher_context_t *ctx, const unsigned char *tag, size_t tag_len); /* 0x029bc790 */
int mbedtls_cipher_crypt(struct mbedtls_cipher_context_t *ctx, const unsigned char *iv, size_t iv_len, const unsigned char *input, size_t ilen, unsigned char *output, size_t *olen); /* 0x029bc8c8 */
void *xts_aes_ctx_alloc(void); /* 0x029bcc48 */
void *kw_ctx_alloc(void); /* 0x029bccd0 */
void *gcm_ctx_alloc(void); /* 0x029bcd60 */
void *des_ctx_alloc(void); /* 0x029bcdf0 */
void *des3_ctx_alloc(void); /* 0x029bce78 */
void *chachapoly_ctx_alloc(void); /* 0x029bcf10 */
void *chacha20_ctx_alloc(void); /* 0x029bcf9c */
int chacha20_setkey_wrap(void *ctx, const unsigned char *key, unsigned int key_bitlen); /* 0x029bcfe0 */
int chacha20_stream_wrap(void *ctx, size_t length, const unsigned char *input, unsigned char *output); /* 0x029bd008 */
void *ccm_ctx_alloc(void); /* 0x029bd054 */
void *camellia_ctx_alloc(void); /* 0x029bd0e8 */
void *aria_ctx_alloc(void); /* 0x029bd178 */
void *aes_ctx_alloc(void); /* 0x029bd210 */
int cmac_multiply_by_u(unsigned char *output, const unsigned char *input, size_t blocksize); /* 0x029bd2b0 */
int mbedtls_cipher_cmac_starts(struct mbedtls_cipher_context_t *ctx, const unsigned char *key, size_t keybits); /* 0x029bd338 */
int mbedtls_cipher_cmac_update(struct mbedtls_cipher_context_t *ctx, const unsigned char *input, size_t ilen); /* 0x029bd3d8 */
int mbedtls_cipher_cmac_finish(struct mbedtls_cipher_context_t *ctx, unsigned char *output); /* 0x029bd630 */
int mbedtls_ct_memcmp(const void *a, const void *b, size_t n); /* 0x029bdb58 */
int mbedtls_ct_memcmp_partial(const void *a, const void *b, size_t n, size_t skip_head, size_t skip_tail); /* 0x029bdbd8 */
void mbedtls_ct_memmove_left(void *start, size_t total, size_t offset); /* 0x029bdc60 */
void mbedtls_ct_memcpy_if(size_t condition, unsigned char *dest, const unsigned char *src1, const unsigned char *src2, size_t len); /* 0x029bdcf8 */
void mbedtls_ct_zeroize_if(size_t condition, void *buf, size_t len); /* 0x029bddf0 */
int block_cipher_df(unsigned char *output, const unsigned char *data, size_t data_len); /* 0x029bde58 */
int mbedtls_ctr_drbg_reseed_internal(struct mbedtls_ctr_drbg_context *ctx, const unsigned char *additional, size_t len, size_t nonce_len); /* 0x029be1b0 */
void mbedtls_ctr_drbg_init(struct mbedtls_ctr_drbg_context *ctx); /* 0x029be2e0 */
void mbedtls_ctr_drbg_free(struct mbedtls_ctr_drbg_context *ctx); /* 0x029be320 */
int mbedtls_ctr_drbg_update(struct mbedtls_ctr_drbg_context *ctx, const unsigned char *additional, size_t add_len); /* 0x029be3b0 */
int mbedtls_ctr_drbg_seed(struct mbedtls_ctr_drbg_context *ctx, int (*f_entropy)(void *, unsigned char *, size_t), void *p_entropy, const unsigned char *custom, size_t len); /* 0x029be420 */
int mbedtls_ctr_drbg_random_with_add(void *p_rng, unsigned char *output, size_t output_len, const unsigned char *additional, size_t add_len); /* 0x029be4c0 */
int mbedtls_ctr_drbg_random(void *p_rng, unsigned char *output, size_t output_len); /* 0x029be670 */
void des3_set3key(uint32_t esk[96], uint32_t dsk[96], const unsigned char key[24]); /* 0x029bebb0 */
int mbedtls_des_crypt_ecb(struct mbedtls_des_context *ctx, const unsigned char input[8], unsigned char output[8]); /* 0x029bed90 */
int mbedtls_des_crypt_cbc(struct mbedtls_des_context *ctx, int mode, size_t length, unsigned char iv[8], const unsigned char *input, unsigned char *output); /* 0x029bef90 */
int mbedtls_des3_crypt_ecb(struct mbedtls_des3_context *ctx, const unsigned char input[8], unsigned char output[8]); /* 0x029bf0a0 */
int mbedtls_des3_crypt_cbc(struct mbedtls_des3_context *ctx, int mode, size_t length, unsigned char iv[8], const unsigned char *input, unsigned char *output); /* 0x029bf4e8 */
int dhm_read_bignum(struct mbedtls_mpi *X, unsigned char **p, const unsigned char *end); /* 0x029bf5f8 */
int dhm_check_range(const struct mbedtls_mpi *param, const struct mbedtls_mpi *P); /* 0x029bf678 */
int dhm_random_below(struct mbedtls_mpi *R, const struct mbedtls_mpi *M, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029bf6f0 */
int dhm_make_common(struct mbedtls_dhm_context *ctx, int x_size, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029bf740 */
void mbedtls_dhm_free(struct mbedtls_dhm_context *ctx); /* 0x029bf820 */
int mbedtls_dhm_calc_secret(struct mbedtls_dhm_context *ctx, unsigned char *output, size_t output_size, size_t *olen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029bfc50 */
int mbedtls_dhm_parse_dhm(struct mbedtls_dhm_context *dhm, const unsigned char *dhmin, size_t dhminlen); /* 0x029bffc0 */
int mbedtls_ecdh_compute_shared(struct mbedtls_ecp_group *grp, struct mbedtls_mpi *z, const struct mbedtls_ecp_point *Q, const struct mbedtls_mpi *d, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c0180 */
int mbedtls_ecdh_gen_public(struct mbedtls_ecp_group *grp, struct mbedtls_mpi *d, struct mbedtls_ecp_point *Q, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c0240 */
void mbedtls_ecdh_init(struct mbedtls_ecdh_context *ctx); /* 0x029c02e0 */
void mbedtls_ecdh_free(struct mbedtls_ecdh_context *ctx); /* 0x029c0378 */
int mbedtls_ecdh_make_params(struct mbedtls_ecdh_context *ctx, size_t *olen, unsigned char *buf, size_t blen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c03f0 */
int mbedtls_ecdh_read_params(struct mbedtls_ecdh_context *ctx, const unsigned char **buf, const unsigned char *end); /* 0x029c04d4 */
int mbedtls_ecdh_make_public(struct mbedtls_ecdh_context *ctx, size_t *olen, unsigned char *buf, size_t blen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c0628 */
int mbedtls_ecdh_read_public(struct mbedtls_ecdh_context *ctx, const unsigned char *buf, size_t blen); /* 0x029c06d8 */
int mbedtls_ecdh_calc_secret(struct mbedtls_ecdh_context *ctx, size_t *olen, unsigned char *buf, size_t blen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c0740 */
int derive_mpi(const struct mbedtls_ecp_group *grp, struct mbedtls_mpi *x, const unsigned char *buf, size_t blen); /* 0x029c0820 */
int mbedtls_ecdsa_sign_restartable(struct mbedtls_ecp_group *grp, struct mbedtls_mpi *r, struct mbedtls_mpi *s, const struct mbedtls_mpi *d, const unsigned char *buf, size_t blen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, int (*f_rng_blind)(void *, unsigned char *, size_t), void *p_rng_blind, struct mbedtls_ecdsa_restart_ctx *rs_ctx); /* 0x029c08f0 */
int mbedtls_ecdsa_sign(struct mbedtls_ecp_group *grp, struct mbedtls_mpi *r, struct mbedtls_mpi *s, const struct mbedtls_mpi *d, const unsigned char *buf, size_t blen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c0ba8 */
int mbedtls_ecdsa_sign_det_restartable(struct mbedtls_ecp_group *grp, struct mbedtls_mpi *r, struct mbedtls_mpi *s, const struct mbedtls_mpi *d, const unsigned char *buf, size_t blen, int md_alg, int (*f_rng_blind)(void *, unsigned char *, size_t), void *p_rng_blind, struct mbedtls_ecdsa_restart_ctx *rs_ctx); /* 0x029c0bd0 */
int mbedtls_ecdsa_sign_det_ext(struct mbedtls_ecp_group *grp, struct mbedtls_mpi *r, struct mbedtls_mpi *s, const struct mbedtls_mpi *d, const unsigned char *buf, size_t blen, int md_alg, int (*f_rng_blind)(void *, unsigned char *, size_t), void *p_rng_blind); /* 0x029c0d20 */
int mbedtls_ecdsa_verify_restartable(struct mbedtls_ecp_group *grp, const unsigned char *buf, size_t blen, const struct mbedtls_ecp_point *Q, const struct mbedtls_mpi *r, const struct mbedtls_mpi *s, struct mbedtls_ecdsa_restart_ctx *rs_ctx); /* 0x029c0d48 */
int mbedtls_ecdsa_verify(struct mbedtls_ecp_group *grp, const unsigned char *buf, size_t blen, const struct mbedtls_ecp_point *Q, const struct mbedtls_mpi *r, const struct mbedtls_mpi *s); /* 0x029c0f68 */
int mbedtls_ecdsa_write_signature_restartable(struct mbedtls_ecp_keypair *ctx, int md_alg, const unsigned char *hash, size_t hlen, unsigned char *sig, size_t sig_size, size_t *slen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, struct mbedtls_ecdsa_restart_ctx *rs_ctx); /* 0x029c0f70 */
int mbedtls_ecdsa_read_signature_restartable(struct mbedtls_ecp_keypair *ctx, const unsigned char *hash, size_t hlen, const unsigned char *sig, size_t slen, struct mbedtls_ecdsa_restart_ctx *rs_ctx); /* 0x029c1140 */
int mbedtls_ecdsa_read_signature(struct mbedtls_ecp_keypair *ctx, const unsigned char *hash, size_t hlen, const unsigned char *sig, size_t slen); /* 0x029c1240 */
int mbedtls_ecdsa_from_keypair(struct mbedtls_ecp_keypair *ctx, const struct mbedtls_ecp_keypair *key); /* 0x029c12a0 */
int ecjpake_write_len_point(unsigned char **p, const unsigned char *end, const struct mbedtls_ecp_group *grp, const int pf, const struct mbedtls_ecp_point *P); /* 0x029c1328 */
int ecjpake_hash(const int md_type, const struct mbedtls_ecp_group *grp, const int pf, const struct mbedtls_ecp_point *G, const struct mbedtls_ecp_point *V, const struct mbedtls_ecp_point *X, const char *id, struct mbedtls_mpi *h); /* 0x029c13b0 */
int ecjpake_zkp_write(const int md_type, const struct mbedtls_ecp_group *grp, const int pf, const struct mbedtls_ecp_point *G, const struct mbedtls_mpi *x, const struct mbedtls_ecp_point *X, const char *id, unsigned char **p, const unsigned char *end, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c1528 */
int ecjpake_ecp_add3(struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *R, const struct mbedtls_ecp_point *A, const struct mbedtls_ecp_point *B, const struct mbedtls_ecp_point *C); /* 0x029c1700 */
int ecjpake_mul_secret(struct mbedtls_mpi *R, int sign, const struct mbedtls_mpi *X, const struct mbedtls_mpi *S, const struct mbedtls_mpi *N, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c17c8 */
int mbedtls_ecjpake_derive_k(struct mbedtls_ecjpake_context *ctx, struct mbedtls_ecp_point *K, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c18b0 */
int ecjpake_kkp_read(const int md_type, const struct mbedtls_ecp_group *grp, const int pf, const struct mbedtls_ecp_point *G, struct mbedtls_ecp_point *X, const char *id, const unsigned char **p, const unsigned char *end); /* 0x029c19a8 */
void mbedtls_ecjpake_free(struct mbedtls_ecjpake_context *ctx); /* 0x029c1bb8 */
void mbedtls_ecjpake_init(struct mbedtls_ecjpake_context *ctx); /* 0x029c1c18 */
int mbedtls_ecjpake_read_round_one(struct mbedtls_ecjpake_context *ctx, const unsigned char *buf, size_t len); /* 0x029c1da0 */
int mbedtls_ecjpake_write_round_one(struct mbedtls_ecjpake_context *ctx, unsigned char *buf, size_t len, size_t *olen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c1e80 */
int mbedtls_ecjpake_read_round_two(struct mbedtls_ecjpake_context *ctx, const unsigned char *buf, size_t len); /* 0x029c2060 */
int mbedtls_ecjpake_write_round_two(struct mbedtls_ecjpake_context *ctx, unsigned char *buf, size_t len, size_t *olen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c2170 */
int mbedtls_ecjpake_derive_secret(struct mbedtls_ecjpake_context *ctx, unsigned char *buf, size_t len, size_t *olen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c2338 */
int mbedtls_ecjpake_write_shared_key(struct mbedtls_ecjpake_context *ctx, unsigned char *buf, size_t len, size_t *olen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c2410 */
int ecp_safe_invert_jac(const struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *Q, unsigned char inv); /* 0x029c24a0 */
int mbedtls_mpi_sub_mod(const struct mbedtls_ecp_group *grp, struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029c2528 */
int mbedtls_mpi_mul_mod(const struct mbedtls_ecp_group *grp, struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029c25c0 */
int mbedtls_mpi_add_mod(const struct mbedtls_ecp_group *grp, struct mbedtls_mpi *X, const struct mbedtls_mpi *A, const struct mbedtls_mpi *B); /* 0x029c26f0 */
int mbedtls_mpi_shift_l_mod(const struct mbedtls_ecp_group *grp, struct mbedtls_mpi *X); /* 0x029c2898 */
int ecp_sw_rhs(const struct mbedtls_ecp_group *grp, struct mbedtls_mpi *rhs, const struct mbedtls_mpi *X); /* 0x029c2920 */
int ecp_randomize_mxz(const struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *P, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c2c28 */
int ecp_randomize_jac(const struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *pt, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c2ec0 */
int ecp_normalize_jac(const struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *pt); /* 0x029c3418 */
int ecp_normalize_jac_many(const struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *T[], size_t T_size); /* 0x029c3870 */
const struct mbedtls_ecp_curve_info *mbedtls_ecp_curve_info_from_name(const char *name); /* 0x029c4e38 */
void mbedtls_ecp_group_init(struct mbedtls_ecp_group *grp); /* 0x029c4ef8 */
void mbedtls_ecp_group_free(struct mbedtls_ecp_group *grp); /* 0x029c4f90 */
int mbedtls_ecp_copy(struct mbedtls_ecp_point *P, const struct mbedtls_ecp_point *Q); /* 0x029c5080 */
int mbedtls_ecp_set_zero(struct mbedtls_ecp_point *pt); /* 0x029c50d8 */
int ecp_mul_comb_after_precomp(const struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *R, const struct mbedtls_mpi *m, const struct mbedtls_ecp_point *T, unsigned char T_size, unsigned char w, size_t d, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, struct mbedtls_ecp_restart_ctx *rs_ctx); /* 0x029c5928 */
int mbedtls_ecp_is_zero(struct mbedtls_ecp_point *pt); /* 0x029c5c68 */
int mbedtls_ecp_point_cmp(const struct mbedtls_ecp_point *P, const struct mbedtls_ecp_point *Q); /* 0x029c5c90 */
int mbedtls_ecp_point_read_string(struct mbedtls_ecp_point *P, int radix, const char *x, const char *y); /* 0x029c5ce8 */
int mbedtls_ecp_point_write_binary(const struct mbedtls_ecp_group *grp, const struct mbedtls_ecp_point *P, int format, size_t *olen, unsigned char *buf, size_t buflen); /* 0x029c5d48 */
int mbedtls_ecp_point_read_binary(const struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *pt, const unsigned char *buf, size_t ilen); /* 0x029c5ed8 */
int mbedtls_ecp_tls_read_point(const struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *pt, const unsigned char **buf, size_t buf_len); /* 0x029c61d8 */
int mbedtls_ecp_tls_write_point(const struct mbedtls_ecp_group *grp, const struct mbedtls_ecp_point *pt, int format, size_t *olen, unsigned char *buf, size_t blen); /* 0x029c6220 */
int mbedtls_ecp_tls_read_group(struct mbedtls_ecp_group *grp, const unsigned char **buf, size_t len); /* 0x029c62f8 */
int mbedtls_ecp_tls_write_group(const struct mbedtls_ecp_group *grp, size_t *olen, unsigned char *buf, size_t blen); /* 0x029c6328 */
int mbedtls_ecp_check_pubkey(const struct mbedtls_ecp_group *grp, const struct mbedtls_ecp_point *pt); /* 0x029c6388 */
int mbedtls_ecp_check_privkey(const struct mbedtls_ecp_group *grp, const struct mbedtls_mpi *d); /* 0x029c66b0 */
int mbedtls_ecp_mul_shortcuts(struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *R, const struct mbedtls_mpi *m, const struct mbedtls_ecp_point *P); /* 0x029c75c8 */
int mbedtls_ecp_muladd_restartable_part_0(struct mbedtls_ecp_group *grp, struct mbedtls_ecp_point *R, const struct mbedtls_mpi *m, const struct mbedtls_ecp_point *P, const struct mbedtls_mpi *n, const struct mbedtls_ecp_point *Q); /* 0x029c7768 */
int mbedtls_ecp_gen_privkey(const struct mbedtls_ecp_group *grp, struct mbedtls_mpi *d, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c78b0 */
int mbedtls_ecp_gen_keypair_base(struct mbedtls_ecp_group *grp, const struct mbedtls_ecp_point *G, struct mbedtls_mpi *d, struct mbedtls_ecp_point *Q, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029c79b0 */
int mbedtls_ecp_write_key(struct mbedtls_ecp_keypair *key, unsigned char *buf, size_t buflen); /* 0x029c7d0c */
int mbedtls_ecp_write_key_ext(const struct mbedtls_ecp_keypair *key, size_t *olen, unsigned char *buf, size_t buflen); /* 0x029c7db0 */
int mbedtls_ecp_export(const struct mbedtls_ecp_keypair *key, struct mbedtls_ecp_group *grp, struct mbedtls_mpi *d, struct mbedtls_ecp_point *Q); /* 0x029c7fc0 */
int ecp_mod_p448(struct mbedtls_mpi *N); /* 0x029c8038 */
int ecp_mod_p224k1(struct mbedtls_mpi *N); /* 0x029c8258 */
int ecp_mod_p521(struct mbedtls_mpi *N); /* 0x029c8430 */
void mbedtls_ecp_fix_negative(uint64_t *Np, signed short *Ns, signed char c, size_t bits); /* 0x029c8500 */
int ecp_mod_p384(struct mbedtls_mpi *N); /* 0x029c8580 */
int ecp_mod_p256(struct mbedtls_mpi *N); /* 0x029c8b78 */
int ecp_mod_p224(struct mbedtls_mpi *N); /* 0x029c9050 */
int ecp_mod_p192(struct mbedtls_mpi *N); /* 0x029c9330 */
int ecp_mod_p256k1(struct mbedtls_mpi *N); /* 0x029c93f0 */
int ecp_mod_p192k1(struct mbedtls_mpi *N); /* 0x029c95b8 */
int entropy_update(struct mbedtls_entropy_context *ctx, unsigned char source_id, const unsigned char *data, size_t len); /* 0x029ca0c0 */
int entropy_gather_internal(struct mbedtls_entropy_context *ctx); /* 0x029ca1c8 */
void mbedtls_entropy_init(struct mbedtls_entropy_context *ctx); /* 0x029ca2e8 */
void mbedtls_entropy_free(struct mbedtls_entropy_context *ctx); /* 0x029ca320 */
int mbedtls_entropy_func(void *data, unsigned char *output, size_t len); /* 0x029ca3d8 */
const char *mbedtls_high_level_strerr(int error_code); /* 0x029ca5b8 */
const char *mbedtls_low_level_strerr(int error_code); /* 0x029cb6a0 */
void mbedtls_strerror(int ret, char *buf, size_t buflen); /* 0x029cb9b0 */
void gcm_mult(struct mbedtls_gcm_context *ctx, const unsigned char x[16], unsigned char output[16]); /* 0x029cbaf0 */
int gcm_mask(struct mbedtls_gcm_context *ctx, unsigned char ectr[16], size_t offset, size_t use_len, const unsigned char *input, unsigned char *output); /* 0x029cbbd8 */
int mbedtls_gcm_starts(struct mbedtls_gcm_context *ctx, int mode, const unsigned char *iv, size_t iv_len); /* 0x029cbed0 */
int mbedtls_gcm_update_ad(struct mbedtls_gcm_context *ctx, const unsigned char *add, size_t add_len); /* 0x029cc010 */
int mbedtls_gcm_update(struct mbedtls_gcm_context *ctx, const unsigned char *input, size_t input_length, unsigned char *output, size_t output_size, size_t *output_length); /* 0x029cc188 */
int mbedtls_gcm_finish(struct mbedtls_gcm_context *ctx, unsigned char *output, size_t output_size, size_t *output_length, unsigned char *tag, size_t tag_len); /* 0x029cc3d0 */
int mbedtls_gcm_crypt_and_tag(struct mbedtls_gcm_context *ctx, int mode, size_t length, const unsigned char *iv, size_t iv_len, const unsigned char *add, size_t add_len, const unsigned char *input, unsigned char *output, size_t tag_len, unsigned char *tag); /* 0x029cc530 */
int mbedtls_gcm_auth_decrypt(struct mbedtls_gcm_context *ctx, size_t length, const unsigned char *iv, size_t iv_len, const unsigned char *add, size_t add_len, const unsigned char *tag, size_t tag_len, const unsigned char *input, unsigned char *output); /* 0x029cc5e0 */
int mbedtls_hkdf_extract(const struct mbedtls_md_info_t *md, const unsigned char *salt, size_t salt_len, const unsigned char *ikm, size_t ikm_len, unsigned char *prk); /* 0x029cc6b8 */
int mbedtls_hkdf_expand(const struct mbedtls_md_info_t *md, const unsigned char *prk, size_t prk_len, const unsigned char *info, size_t info_len, unsigned char *okm, size_t okm_len); /* 0x029cc730 */
int mbedtls_hkdf(const struct mbedtls_md_info_t *md, const unsigned char *salt, size_t salt_len, const unsigned char *ikm, size_t ikm_len, const unsigned char *info, size_t info_len, unsigned char *okm, size_t okm_len); /* 0x029cc908 */
int mbedtls_hmac_drbg_update(struct mbedtls_hmac_drbg_context *ctx, const unsigned char *additional, size_t add_len); /* 0x029cc9c0 */
int hmac_drbg_reseed_core(struct mbedtls_hmac_drbg_context *ctx, const unsigned char *additional, size_t len, int use_nonce); /* 0x029ccb08 */
int mbedtls_hmac_drbg_seed_buf(struct mbedtls_hmac_drbg_context *ctx, const struct mbedtls_md_info_t *md_info, const unsigned char *data, size_t data_len); /* 0x029ccc30 */
int mbedtls_hmac_drbg_random_with_add(void *p_rng, unsigned char *output, size_t out_len, const unsigned char *additional, size_t add_len); /* 0x029ccdf0 */
int mbedtls_lmots_export_public_key(const struct mbedtls_lmots_public_t *ctx, unsigned char *key, size_t key_size, size_t *key_len); /* 0x029cd0f8 */
int mbedtls_lms_export_public_key(const struct mbedtls_lms_public_t *ctx, unsigned char *key, size_t key_size, size_t *key_len); /* 0x029cd808 */
void mbedtls_md_free(struct mbedtls_md_context_t *ctx); /* 0x029cdd18 */
int mbedtls_md_clone_part_0(struct mbedtls_md_context_t *dst, const struct mbedtls_md_context_t *src, const struct mbedtls_md_info_t *md_info); /* 0x029cde54 */
int mbedtls_md_setup(struct mbedtls_md_context_t *ctx, const struct mbedtls_md_info_t *md_info, int hmac); /* 0x029cdf40 */
int mbedtls_md_starts(struct mbedtls_md_context_t *ctx); /* 0x029ce0d8 */
int mbedtls_md_update(struct mbedtls_md_context_t *ctx, const unsigned char *input, size_t ilen); /* 0x029ce1d0 */
int mbedtls_md_finish(struct mbedtls_md_context_t *ctx, unsigned char *output); /* 0x029ce258 */
int mbedtls_md(const struct mbedtls_md_info_t *md_info, const unsigned char *input, size_t ilen, unsigned char *output); /* 0x029ce2e0 */
int mbedtls_md_hmac_starts(struct mbedtls_md_context_t *ctx, const unsigned char *key, size_t keylen); /* 0x029ce530 */
int mbedtls_md_hmac_finish(struct mbedtls_md_context_t *ctx, unsigned char *output); /* 0x029ce740 */
int mbedtls_md_hmac_reset(struct mbedtls_md_context_t *ctx); /* 0x029ce7f0 */
int mbedtls_md_hmac(const struct mbedtls_md_info_t *md_info, const unsigned char *key, size_t keylen, const unsigned char *input, size_t ilen, unsigned char *output); /* 0x029ce858 */
int mbedtls_internal_md5_process(struct mbedtls_md5_context *ctx, const unsigned char data[64]); /* 0x029ce9c8 */
int mbedtls_md5_update_part_0(struct mbedtls_md5_context *ctx, const unsigned char *input, size_t ilen); /* 0x029cf3f8 */
uint32_t mbedtls_md5_update(uint64_t arg0, uint64_t arg1, uint64_t arg2); /* 0x029cf508 */
int mbedtls_md5_finish(struct mbedtls_md5_context *ctx, unsigned char output[16]); /* 0x029cf518 */
int mbedtls_md5(const unsigned char *input, size_t ilen, unsigned char output[16]); /* 0x029cf608 */
int oid_subidentifier_encode_into(unsigned char **p, unsigned char *bound, unsigned int value); /* 0x029cfdd8 */
const struct oid_sig_alg_t *oid_sig_alg_from_asn1(const struct mbedtls_asn1_buf *oid); /* 0x029cfe60 */
int mbedtls_oid_get_attr_short_name(const struct mbedtls_asn1_buf *oid, const char * *short_name); /* 0x029cfec8 */
int mbedtls_oid_get_pk_alg(const struct mbedtls_asn1_buf *oid, int *pk_alg); /* 0x029d01d8 */
int mbedtls_oid_get_cipher_alg(const struct mbedtls_asn1_buf *oid, int *cipher_alg); /* 0x029d0490 */
int mbedtls_oid_get_oid_by_md(int md_alg, const char **oid, size_t *olen); /* 0x029d05c0 */
int mbedtls_oid_get_md_hmac(const struct mbedtls_asn1_buf *oid, int *md_hmac); /* 0x029d0610 */
int mbedtls_oid_get_pkcs12_pbe_alg(const struct mbedtls_asn1_buf *oid, int *md_alg, int *cipher_alg); /* 0x029d06a8 */
int mbedtls_oid_get_numeric_string(char *buf, size_t size, const struct mbedtls_asn1_buf *oid); /* 0x029d0758 */
int mbedtls_oid_from_numeric_string(struct mbedtls_asn1_buf *oid, const char *oid_str, size_t size); /* 0x029d08f0 */
int pem_get_iv(const unsigned char *s, unsigned char *iv, size_t iv_len); /* 0x029d0be8 */
int pem_pbkdf1(unsigned char *key, size_t keylen, unsigned char *iv, const unsigned char *pwd, size_t pwdlen); /* 0x029d0cb0 */
int pem_des3_decrypt(unsigned char des3_iv[8], unsigned char *buf, size_t buflen, const unsigned char *pwd, size_t pwdlen); /* 0x029d0e48 */
int pem_aes_decrypt(unsigned char aes_iv[16], unsigned int keylen, unsigned char *buf, size_t buflen, const unsigned char *pwd, size_t pwdlen); /* 0x029d0f00 */
int mbedtls_pem_read_buffer(struct mbedtls_pem_context *ctx, const char *header, const char *footer, const unsigned char *data, const unsigned char *pwd, size_t pwdlen, size_t *use_len); /* 0x029d0fd8 */
void mbedtls_pem_free(struct mbedtls_pem_context *ctx); /* 0x029d1830 */
int mbedtls_pem_write_buffer(const char *header, const char *footer, const unsigned char *der_data, size_t der_len, unsigned char *buf, size_t buf_len, size_t *olen); /* 0x029d1878 */
void mbedtls_pk_free(struct mbedtls_pk_context *ctx); /* 0x029d2050 */
uint64_t crypto_record_by_type(int32_t param_1); /* 0x029d2098 */
uint64_t crypto_construct_key_record(int64_t *param_1, int64_t param_2); /* 0x029d20c0 */
int mbedtls_pk_get_psa_attributes(const struct mbedtls_pk_context *pk, uint32_t usage, struct psa_key_attributes_s *attributes); /* 0x029d21d0 */
uint64_t diagnostic_call_record_handler(int64_t *param_1); /* 0x029d2b30 */
int mbedtls_pk_ecc_set_key(struct mbedtls_pk_context *pk, unsigned char *key, size_t key_len); /* 0x029d2c68 */
int mbedtls_pk_ecc_set_pubkey(struct mbedtls_pk_context *pk, const unsigned char *pub, size_t pub_len); /* 0x029d2cf8 */
size_t rsa_alt_get_bitlen(struct mbedtls_pk_context *pk); /* 0x029d2e00 */
int64_t crypto_record_allocate_0xe8(void); /* 0x029d2fb8 */
int rsa_verify_wrap(struct mbedtls_pk_context *pk, int md_alg, const unsigned char *hash, size_t hash_len, const unsigned char *sig, size_t sig_len); /* 0x029d31f4 */
int64_t crypto_record_allocate_0x100(void); /* 0x029d32d0 */
int ecdsa_verify_wrap(struct mbedtls_pk_context *pk, int md_alg, const unsigned char *hash, size_t hash_len, const unsigned char *sig, size_t sig_len); /* 0x029d3320 */
int mbedtls_pkcs12_derivation(unsigned char *data, size_t datalen, const unsigned char *pwd, size_t pwdlen, const unsigned char *salt, size_t saltlen, int md_type, int id, int iterations); /* 0x029d3458 */
int mbedtls_pkcs12_pbe_ext(struct mbedtls_asn1_buf *pbe_params, int mode, int cipher_type, int md_type, const unsigned char *pwd, size_t pwdlen, const unsigned char *data, size_t len, unsigned char *output, size_t output_size, size_t *output_len); /* 0x029d3850 */
int pkcs5_pbkdf2_hmac(struct mbedtls_md_context_t *ctx, const unsigned char *password, size_t plen, const unsigned char *salt, size_t slen, unsigned int iteration_count, uint32_t key_length, unsigned char *output); /* 0x029d3c00 */
int mbedtls_pkcs5_pbkdf2_hmac_ext(int md_alg, const unsigned char *password, size_t plen, const unsigned char *salt, size_t slen, unsigned int iteration_count, uint32_t key_length, unsigned char *output); /* 0x029d3e48 */
int mbedtls_pkcs5_pbes2_ext(const struct mbedtls_asn1_buf *pbe_params, int mode, const unsigned char *pwd, size_t pwdlen, const unsigned char *data, size_t datalen, unsigned char *output, size_t output_size, size_t *output_len); /* 0x029d3f00 */
int pk_use_ecparams(const struct mbedtls_asn1_buf *params, struct mbedtls_pk_context *pk); /* 0x029d43b0 */
int pk_parse_key_sec1_der(struct mbedtls_pk_context *pk, const unsigned char *key, size_t keylen, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029d48e0 */
uint64_t crypto_parse_encrypted_private_der(uint64_t param_1, int64_t param_2, int64_t param_3, uint64_t param_4, int64_t param_5, uint64_t param_6, uint64_t param_7); /* 0x029d4e08 */
int32_t crypto_parse_public_der(int64_t *param_1, uint64_t param_2, uint64_t *param_3); /* 0x029d4ff8 */
int32_t crypto_parse_private_pem(uint64_t *param_1, int64_t param_2, int64_t param_3, uint64_t param_4, int64_t param_5, uint64_t param_6, uint64_t param_7); /* 0x029d51b8 */
int pk_write_ec_pubkey_isra_0(unsigned char **p, unsigned char *start, const struct mbedtls_pk_info_t *pk_info, void *pk_ctx); /* 0x029d58c0 */
int pk_write_ec_private_isra_0(unsigned char **p, unsigned char *start, const struct mbedtls_pk_info_t *pk_info, void *pk_ctx); /* 0x029d5954 */
int mbedtls_pk_write_pubkey(unsigned char **p, unsigned char *start, const struct mbedtls_pk_context *key); /* 0x029d5a18 */
void mbedtls_platform_zeroize(void *buf, size_t len); /* 0x029d6370 */
void mbedtls_zeroize_and_free(void *buf, size_t len); /* 0x029d6390 */
void poly1305_process(struct mbedtls_poly1305_context *ctx, size_t nblocks, const unsigned char *input, uint32_t needs_padding); /* 0x029d63d0 */
int mbedtls_poly1305_starts(struct mbedtls_poly1305_context *ctx, const unsigned char key[32]); /* 0x029d6580 */
int mbedtls_poly1305_update(struct mbedtls_poly1305_context *ctx, const unsigned char *input, size_t ilen); /* 0x029d6610 */
int mbedtls_poly1305_finish(struct mbedtls_poly1305_context *ctx, unsigned char mac[16]); /* 0x029d6738 */
int mbedtls_poly1305_mac(const unsigned char key[32], const unsigned char *input, size_t ilen, unsigned char mac[16]); /* 0x029d6854 */
int psa_key_algorithm_permits(uint16_t key_type, uint32_t policy_alg, uint32_t requested_alg); /* 0x029d6e10 */
int32_t psa_mac_finalize_alg_and_key_validation(uint32_t alg, const struct psa_key_attributes_s *attributes, uint8_t *mac_size); /* 0x029d7268 */
int32_t psa_aead_check_algorithm(uint32_t alg); /* 0x029d7558 */
int32_t psa_tls12_prf_set_key(struct psa_tls12_prf_key_derivation_s *prf, const uint8_t *data, size_t data_length); /* 0x029d7608 */
int32_t psa_tls12_prf_input(struct psa_tls12_prf_key_derivation_s *prf, uint16_t step, const uint8_t *data, size_t data_length); /* 0x029d7690 */
int32_t psa_hash_finish_internal(struct psa_hash_operation_s *operation, uint8_t *hash, size_t hash_size, size_t *hash_length); /* 0x029d77a8 */
void psa_des_set_key_parity(uint8_t *data, size_t data_size); /* 0x029d7840 */
int32_t psa_pake_complete_inputs(struct psa_pake_operation_s *operation); /* 0x029d7898 */
int32_t psa_sign_verify_check_alg_part_0(uint32_t alg); /* 0x029d79c0 */
int32_t psa_sign_verify_check_alg(int input_is_message, uint32_t alg); /* 0x029d7a50 */
int32_t psa_mac_compute_internal(uint32_t key, uint32_t alg, const uint8_t *input, size_t input_length, uint8_t *mac, size_t mac_size, size_t *mac_length, int is_sign); /* 0x029d7ce8 */
int32_t psa_mac_setup(struct psa_mac_operation_s *operation, uint32_t key, uint32_t alg, int is_sign); /* 0x029d7e40 */
int32_t psa_crypto_local_input_alloc_part_0(const uint8_t *input, size_t input_len, struct psa_crypto_local_input_s *local_input); /* 0x029d82a0 */
int32_t psa_crypto_local_output_alloc_part_0(uint8_t *output, size_t output_len, struct psa_crypto_local_output_s *local_output); /* 0x029d8300 */
int32_t psa_key_derivation_start_hmac(struct psa_mac_operation_s *operation, uint32_t hash_alg, const uint8_t *hmac_key, size_t hmac_key_length); /* 0x029d83a8 */
int32_t mbedtls_to_psa_error(int ret); /* 0x029d8530 */
int32_t psa_generate_random_internal(uint8_t *output, size_t output_size); /* 0x029d8940 */
int32_t psa_validate_unstructured_key_bit_size(uint16_t type, size_t bits); /* 0x029d8a08 */
int32_t psa_import_key_into_slot(const struct psa_key_attributes_s *attributes, const uint8_t *data, size_t data_length, uint8_t *key_buffer, size_t key_buffer_size, size_t *key_buffer_length, size_t *bits); /* 0x029d8bc8 */
int32_t psa_destroy_key(uint32_t key); /* 0x029d8df8 */
int32_t psa_get_key_attributes(uint32_t key, struct psa_key_attributes_s *attributes); /* 0x029d8e78 */
int32_t psa_export_key_internal(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint8_t *data, size_t data_size, size_t *data_length); /* 0x029d8ed0 */
int32_t psa_export_public_key_internal(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint8_t *data, size_t data_size, size_t *data_length); /* 0x029d8f74 */
int32_t psa_import_key(const struct psa_key_attributes_s *attributes, const uint8_t *data_external, size_t data_length, uint32_t *key); /* 0x029d90b4 */
int32_t psa_hash_abort(struct psa_hash_operation_s *operation); /* 0x029d94f0 */
int32_t psa_hash_setup(struct psa_hash_operation_s *operation, uint32_t alg); /* 0x029d9540 */
int32_t psa_key_derivation_setup_kdf(struct psa_key_derivation_s *operation, uint32_t kdf_alg); /* 0x029d9610 */
int32_t psa_hash_update(struct psa_hash_operation_s *operation, const uint8_t *input_external, size_t input_length); /* 0x029d9888 */
int32_t psa_hash_verify(struct psa_hash_operation_s *operation, const uint8_t *hash_external, size_t hash_length); /* 0x029d996c */
int32_t psa_hash_compare(uint32_t alg, const uint8_t *input_external, size_t input_length, const uint8_t *hash_external, size_t hash_length); /* 0x029d9a74 */
int32_t psa_mac_update(struct psa_mac_operation_s *operation, const uint8_t *input_external, size_t input_length); /* 0x029d9cb0 */
int32_t psa_mac_verify_finish(struct psa_mac_operation_s *operation, const uint8_t *mac_external, size_t mac_length); /* 0x029d9d94 */
int32_t psa_mac_verify(uint32_t key, uint32_t alg, const uint8_t *input_external, size_t input_length, const uint8_t *mac_external, size_t mac_length); /* 0x029d9ef8 */
int32_t psa_sign_hash_builtin(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *hash, size_t hash_length, uint8_t *signature, size_t signature_size, size_t *signature_length); /* 0x029da028 */
int32_t psa_sign_message_builtin(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *input, size_t input_length, uint8_t *signature, size_t signature_size, size_t *signature_length); /* 0x029da0e8 */
int32_t psa_verify_hash_builtin(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *hash, size_t hash_length, const uint8_t *signature, size_t signature_length); /* 0x029da1e8 */
int32_t psa_verify_message_builtin(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *input, size_t input_length, const uint8_t *signature, size_t signature_length); /* 0x029da2a0 */
int32_t psa_verify_message(uint32_t key, uint32_t alg, const uint8_t *input_external, size_t input_length, const uint8_t *signature_external, size_t signature_length); /* 0x029da390 */
int32_t psa_verify_hash(uint32_t key, uint32_t alg, const uint8_t *hash_external, size_t hash_length, const uint8_t *signature_external, size_t signature_length); /* 0x029da4b4 */
int32_t psa_sign_hash_start(struct psa_sign_hash_interruptible_operation_s *operation, uint32_t key, uint32_t alg, const uint8_t *hash_external, size_t hash_length); /* 0x029da630 */
int32_t psa_verify_hash_start(struct psa_verify_hash_interruptible_operation_s *operation, uint32_t key, uint32_t alg, const uint8_t *hash_external, size_t hash_length, const uint8_t *signature_external, size_t signature_length); /* 0x029da7b0 */
int32_t psa_aead_abort(struct psa_aead_operation_s *operation); /* 0x029dabc8 */
int32_t psa_aead_setup(struct psa_aead_operation_s *operation, int is_encrypt, uint32_t key, uint32_t alg); /* 0x029dac20 */
int32_t psa_key_derivation_abort(struct psa_key_derivation_s *operation); /* 0x029db180 */
int32_t psa_key_agreement_raw_builtin(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *peer_key, size_t peer_key_length, uint8_t *shared_secret, size_t shared_secret_size, size_t *shared_secret_length); /* 0x029db438 */
int32_t psa_generate_key_internal(const struct psa_key_attributes_s *attributes, const struct psa_custom_key_parameters_s *custom, const uint8_t *custom_data, size_t custom_data_length, uint8_t *key_buffer, size_t key_buffer_size, size_t *key_buffer_length); /* 0x029db508 */
int32_t psa_generate_key_custom(const struct psa_key_attributes_s *attributes, const struct psa_custom_key_parameters_s *custom, const uint8_t *custom_data, size_t custom_data_length, uint32_t *key); /* 0x029db604 */
void mbedtls_psa_crypto_free(void); /* 0x029db9d0 */
int32_t psa_crypto_init(void); /* 0x029dba64 */
int32_t psa_crypto_driver_pake_get_password(const struct psa_crypto_driver_pake_inputs_s *inputs, uint8_t *buffer, size_t buffer_size, size_t *buffer_length); /* 0x029dbbe8 */
int32_t psa_crypto_driver_pake_get_user(const struct psa_crypto_driver_pake_inputs_s *inputs, uint8_t *user_id, size_t user_id_size, size_t *user_id_len); /* 0x029dbc68 */
int32_t psa_crypto_driver_pake_get_peer(const struct psa_crypto_driver_pake_inputs_s *inputs, uint8_t *peer_id, size_t peer_id_size, size_t *peer_id_length); /* 0x029dbce8 */
int32_t psa_pake_abort(struct psa_pake_operation_s *operation); /* 0x029dbd78 */
int32_t psa_pake_setup(struct psa_pake_operation_s *operation, const struct psa_pake_cipher_suite_s *cipher_suite); /* 0x029dbe34 */
int32_t psa_pake_set_password_key(struct psa_pake_operation_s *operation, uint32_t password); /* 0x029dbf14 */
int32_t psa_crypto_local_output_free(struct psa_crypto_local_output_s *local_output); /* 0x029dc590 */
int32_t psa_export_key(uint32_t key, uint8_t *data_external, size_t data_size, size_t *data_length); /* 0x029dc5f0 */
int32_t psa_export_public_key(uint32_t key, uint8_t *data_external, size_t data_size, size_t *data_length); /* 0x029dc6ec */
int32_t psa_hash_finish(struct psa_hash_operation_s *operation, uint8_t *hash_external, size_t hash_size, size_t *hash_length); /* 0x029dc7e8 */
int32_t psa_hash_compute(uint32_t alg, const uint8_t *input_external, size_t input_length, uint8_t *hash_external, size_t hash_size, size_t *hash_length); /* 0x029dc878 */
int32_t psa_mac_sign_finish(struct psa_mac_operation_s *operation, uint8_t *mac_external, size_t mac_size, size_t *mac_length); /* 0x029dc980 */
int32_t psa_key_derivation_tls12_prf_generate_next_block(struct psa_tls12_prf_key_derivation_s *tls12_prf, uint32_t alg); /* 0x029dcb14 */
int32_t psa_key_derivation_input_internal(uint32_t *param_1, uint16_t param_2, int16_t param_3, int8_t *param_4, uint64_t param_5); /* 0x029dcdb0 */
int32_t psa_key_derivation_input_bytes(struct psa_key_derivation_s *operation, uint16_t step, const uint8_t *data_external, size_t data_length); /* 0x029dd660 */
int32_t psa_pake_get_implicit_key(struct psa_pake_operation_s *operation, struct psa_key_derivation_s *output); /* 0x029dd6dc */
int32_t psa_key_agreement_internal(struct psa_key_derivation_s *operation, uint16_t step, struct psa_key_slot_s *private_key, const uint8_t *peer_key, size_t peer_key_length); /* 0x029dd8a0 */
int32_t psa_key_derivation_key_agreement(struct psa_key_derivation_s *operation, uint16_t step, uint32_t private_key, const uint8_t *peer_key_external, size_t peer_key_length); /* 0x029dd960 */
int32_t psa_mac_compute(uint32_t key, uint32_t alg, const uint8_t *input_external, size_t input_length, uint8_t *mac_external, size_t mac_size, size_t *mac_length); /* 0x029dda88 */
int32_t psa_generate_random(uint8_t *output_external, size_t output_size); /* 0x029e0698 */
int32_t psa_pake_output(struct psa_pake_operation_s *operation, uint8_t step, uint8_t *output_external, size_t output_size, size_t *output_length); /* 0x029e0704 */
int32_t mbedtls_psa_aead_encrypt(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *nonce, size_t nonce_length, const uint8_t *additional_data, size_t additional_data_length, const uint8_t *plaintext, size_t plaintext_length, uint8_t *ciphertext, size_t ciphertext_size, size_t *ciphertext_length); /* 0x029e0ff8 */
int32_t psa_driver_wrapper_export_public_key(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint8_t *data, size_t data_size, size_t *data_length); /* 0x029e1fa8 */
int32_t mbedtls_psa_ecp_load_representation(uint16_t type, size_t curve_bits, const uint8_t *data, size_t data_length, struct mbedtls_ecp_keypair **p_ecp); /* 0x029e1fc8 */
int32_t mbedtls_psa_ecp_export_key(uint16_t type, struct mbedtls_ecp_keypair *ecp, uint8_t *data, size_t data_size, size_t *data_length); /* 0x029e2218 */
int32_t mbedtls_psa_ecp_import_key(const struct psa_key_attributes_s *attributes, const uint8_t *data, size_t data_length, uint8_t *key_buffer, size_t key_buffer_size, size_t *key_buffer_length, size_t *bits); /* 0x029e2308 */
int32_t mbedtls_psa_ecp_export_public_key(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint8_t *data, size_t data_size, size_t *data_length); /* 0x029e23cc */
int32_t mbedtls_psa_ecp_generate_key(const struct psa_key_attributes_s *attributes, uint8_t *key_buffer, size_t key_buffer_size, size_t *key_buffer_length); /* 0x029e2480 */
int32_t mbedtls_psa_ecdsa_sign_hash(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *hash, size_t hash_length, uint8_t *signature, size_t signature_size, size_t *signature_length); /* 0x029e2560 */
int32_t mbedtls_psa_ecp_load_public_part(struct mbedtls_ecp_keypair *ecp); /* 0x029e2748 */
int32_t mbedtls_psa_ecdsa_verify_hash(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *hash, size_t hash_length, const uint8_t *signature, size_t signature_length); /* 0x029e27a0 */
int32_t mbedtls_psa_key_agreement_ecdh(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *peer_key, size_t peer_key_length, uint8_t *shared_secret, size_t shared_secret_size, size_t *shared_secret_length); /* 0x029e28d8 */
int32_t mbedtls_psa_ffdh_set_prime_generator(size_t key_size, struct mbedtls_mpi *P, struct mbedtls_mpi *G); /* 0x029e2a90 */
int32_t mbedtls_psa_ffdh_export_public_key(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint8_t *data, size_t data_size, size_t *data_length); /* 0x029e2ba0 */
int32_t mbedtls_psa_ffdh_generate_key(const struct psa_key_attributes_s *attributes, uint8_t *key_buffer, size_t key_buffer_size, size_t *key_buffer_length); /* 0x029e2d38 */
int32_t mbedtls_psa_ffdh_import_key(const struct psa_key_attributes_s *attributes, const uint8_t *data, size_t data_length, uint8_t *key_buffer, size_t key_buffer_size, size_t *key_buffer_length, size_t *bits); /* 0x029e2e38 */
int32_t mbedtls_psa_ffdh_key_agreement(const struct psa_key_attributes_s *attributes, const uint8_t *peer_key, size_t peer_key_length, const uint8_t *key_buffer, size_t key_buffer_size, uint8_t *shared_secret, size_t shared_secret_size, size_t *shared_secret_length); /* 0x029e2e90 */
int32_t mbedtls_psa_hash_compute(uint32_t alg, const uint8_t *input, size_t input_length, uint8_t *hash, size_t hash_size, size_t *hash_length); /* 0x029e3828 */
int32_t mbedtls_psa_mac_compute(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *input, size_t input_length, uint8_t *mac, size_t mac_size, size_t *mac_length); /* 0x029e4040 */
int32_t mbedtls_ecjpake_to_psa_error(int ret); /* 0x029e4108 */
int psa_rsa_oaep_set_padding_mode(uint32_t alg, struct mbedtls_rsa_context *rsa); /* 0x029e47f0 */
int32_t psa_rsa_decode_md_type(uint32_t alg, size_t hash_length, int *md_alg); /* 0x029e4850 */
int32_t mbedtls_psa_rsa_load_representation(uint16_t type, const uint8_t *data, size_t data_length, struct mbedtls_rsa_context **p_rsa); /* 0x029e4948 */
int32_t mbedtls_psa_rsa_export_key(uint16_t type, struct mbedtls_rsa_context *rsa, uint8_t *data, size_t data_size, size_t *data_length); /* 0x029e4a58 */
int32_t mbedtls_psa_rsa_import_key(const struct psa_key_attributes_s *attributes, const uint8_t *data, size_t data_length, uint8_t *key_buffer, size_t key_buffer_size, size_t *key_buffer_length, size_t *bits); /* 0x029e4b50 */
int32_t mbedtls_psa_rsa_export_public_key(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint8_t *data, size_t data_size, size_t *data_length); /* 0x029e4be8 */
int32_t mbedtls_psa_rsa_generate_key(const struct psa_key_attributes_s *attributes, const uint8_t *custom_data, size_t custom_data_length, uint8_t *key_buffer, size_t key_buffer_size, size_t *key_buffer_length); /* 0x029e4c60 */
int32_t mbedtls_psa_rsa_sign_hash(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *hash, size_t hash_length, uint8_t *signature, size_t signature_size, size_t *signature_length); /* 0x029e4d58 */
int32_t mbedtls_psa_rsa_verify_hash(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *hash, size_t hash_length, const uint8_t *signature, size_t signature_length); /* 0x029e4ed0 */
int32_t mbedtls_psa_asymmetric_encrypt(const struct psa_key_attributes_s *attributes, const uint8_t *key_buffer, size_t key_buffer_size, uint32_t alg, const uint8_t *input, size_t input_length, const uint8_t *salt, size_t salt_length, uint8_t *output, size_t output_size, size_t *output_length); /* 0x029e505c */
int32_t psa_initialize_key_slots(void); /* 0x029e5430 */
void psa_wipe_all_key_slots(void); /* 0x029e5470 */
int32_t psa_close_key(uint32_t handle); /* 0x029e58bc */
int32_t psa_purge_key(uint32_t key); /* 0x029e5910 */
int convert_raw_to_der_single_int(const unsigned char *raw_buf, size_t raw_len, unsigned char *der_buf_start, unsigned char *der_buf_end); /* 0x029e5a50 */
int convert_der_to_raw_single_int(unsigned char *der, size_t der_len, unsigned char *raw, size_t coordinate_size); /* 0x029e5b58 */
int mbedtls_psa_get_random(void *p_rng, unsigned char *output, size_t output_size); /* 0x029e5f68 */
int mbedtls_ecdsa_raw_to_der(size_t bits, const unsigned char *raw, size_t raw_len, unsigned char *der, size_t der_size, size_t *der_len); /* 0x029e5f90 */
int mbedtls_ecdsa_der_to_raw(size_t bits, const unsigned char *der, size_t der_len, unsigned char *raw, size_t raw_size, size_t *raw_len); /* 0x029e60e0 */
int mbedtls_internal_ripemd160_process(struct mbedtls_ripemd160_context *ctx, const unsigned char data[64]); /* 0x029e62e8 */
int mbedtls_ripemd160_update_part_0(struct mbedtls_ripemd160_context *ctx, const unsigned char *input, size_t ilen); /* 0x029e7930 */
uint32_t mbedtls_ripemd160_update(uint64_t arg0, uint64_t arg1, uint64_t arg2); /* 0x029e7a40 */
int mbedtls_ripemd160_finish(struct mbedtls_ripemd160_context *ctx, unsigned char output[20]); /* 0x029e7a50 */
int mbedtls_ripemd160(const unsigned char *input, size_t ilen, unsigned char output[20]); /* 0x029e7b28 */
int mgf_mask(unsigned char *dst, size_t dlen, unsigned char *src, size_t slen, int md_alg); /* 0x029e7bd0 */
int hash_mprime(const unsigned char *hash, size_t hlen, const unsigned char *salt, size_t slen, unsigned char *out, int md_alg); /* 0x029e7d28 */
int rsa_rsassa_pkcs1_v15_encode(int md_alg, unsigned int hashlen, const unsigned char *hash, size_t dst_len, unsigned char *dst); /* 0x029e7e18 */
int rsa_check_context(struct mbedtls_rsa_context const *ctx, int is_priv); /* 0x029e8060 */
void mbedtls_rsa_free_part_0(struct mbedtls_rsa_context *ctx); /* 0x029e81a0 */
int mbedtls_rsa_import(struct mbedtls_rsa_context *ctx, const struct mbedtls_mpi *N, const struct mbedtls_mpi *P, const struct mbedtls_mpi *Q, const struct mbedtls_mpi *D, const struct mbedtls_mpi *E); /* 0x029e8220 */
int mbedtls_rsa_import_raw(struct mbedtls_rsa_context *ctx, unsigned char const *N, size_t N_len, unsigned char const *P, size_t P_len, unsigned char const *Q, size_t Q_len, unsigned char const *D, size_t D_len, unsigned char const *E, size_t E_len); /* 0x029e82f8 */
int mbedtls_rsa_complete(struct mbedtls_rsa_context *ctx); /* 0x029e83e8 */
int mbedtls_rsa_export_raw(const struct mbedtls_rsa_context *ctx, unsigned char *N, size_t N_len, unsigned char *P, size_t P_len, unsigned char *Q, size_t Q_len, unsigned char *D, size_t D_len, unsigned char *E, size_t E_len); /* 0x029e869c */
int mbedtls_rsa_export(const struct mbedtls_rsa_context *ctx, struct mbedtls_mpi *N, struct mbedtls_mpi *P, struct mbedtls_mpi *Q, struct mbedtls_mpi *D, struct mbedtls_mpi *E); /* 0x029e8838 */
int mbedtls_rsa_write_pubkey(const struct mbedtls_rsa_context *rsa, unsigned char *start, unsigned char **p); /* 0x029e89a8 */
int mbedtls_rsa_export_crt(const struct mbedtls_rsa_context *ctx, struct mbedtls_mpi *DP, struct mbedtls_mpi *DQ, struct mbedtls_mpi *QP); /* 0x029e8af8 */
int mbedtls_rsa_write_key(const struct mbedtls_rsa_context *rsa, unsigned char *start, unsigned char **p); /* 0x029e8bd8 */
void mbedtls_rsa_init(struct mbedtls_rsa_context *ctx); /* 0x029e8e90 */
int mbedtls_rsa_set_padding(struct mbedtls_rsa_context *ctx, int padding, int hash_id); /* 0x029e8eb0 */
int mbedtls_rsa_check_pubkey(const struct mbedtls_rsa_context *ctx); /* 0x029e8f38 */
int mbedtls_rsa_parse_pubkey(struct mbedtls_rsa_context *rsa, const unsigned char *key, size_t keylen); /* 0x029e8fc8 */
int mbedtls_rsa_parse_key(struct mbedtls_rsa_context *rsa, const unsigned char *key, size_t keylen); /* 0x029e90f8 */
int mbedtls_rsa_check_privkey(const struct mbedtls_rsa_context *ctx); /* 0x029e9380 */
int mbedtls_rsa_gen_key(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, unsigned int nbits, int exponent); /* 0x029e9418 */
int mbedtls_rsa_check_pub_priv(const struct mbedtls_rsa_context *pub, const struct mbedtls_rsa_context *prv); /* 0x029e97a0 */
int mbedtls_rsa_public(struct mbedtls_rsa_context *ctx, const unsigned char *input, unsigned char *output); /* 0x029e9800 */
int mbedtls_rsa_private(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, const unsigned char *input, unsigned char *output); /* 0x029e98f0 */
int rsa_rsassa_pss_sign_no_mode_check(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, int md_alg, unsigned int hashlen, const unsigned char *hash, int saltlen, unsigned char *sig); /* 0x029e9ff0 */
int mbedtls_rsa_rsaes_oaep_encrypt(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, const unsigned char *label, size_t label_len, size_t ilen, const unsigned char *input, unsigned char *output); /* 0x029ea228 */
int mbedtls_rsa_pkcs1_encrypt(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, size_t ilen, const unsigned char *input, unsigned char *output); /* 0x029ea500 */
int mbedtls_rsa_rsaes_oaep_decrypt(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, const unsigned char *label, size_t label_len, size_t *olen, const unsigned char *input, unsigned char *output, size_t output_max_len); /* 0x029ea538 */
int mbedtls_rsa_pkcs1_decrypt(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, size_t *olen, const unsigned char *input, unsigned char *output, size_t output_max_len); /* 0x029ea9e0 */
int mbedtls_rsa_rsassa_pss_sign_no_mode_check(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, int md_alg, unsigned int hashlen, const unsigned char *hash, unsigned char *sig); /* 0x029eaa38 */
int mbedtls_rsa_rsassa_pkcs1_v15_sign(struct mbedtls_rsa_context *ctx, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng, int md_alg, unsigned int hashlen, const unsigned char *hash, unsigned char *sig); /* 0x029eaaa0 */
int mbedtls_rsa_rsassa_pss_verify_ext(struct mbedtls_rsa_context *ctx, int md_alg, unsigned int hashlen, const unsigned char *hash, int mgf1_hash_id, int expected_salt_len, const unsigned char *sig); /* 0x029eac88 */
int mbedtls_rsa_rsassa_pkcs1_v15_verify(struct mbedtls_rsa_context *ctx, int md_alg, unsigned int hashlen, const unsigned char *hash, const unsigned char *sig); /* 0x029eaf00 */
int mbedtls_rsa_copy(struct mbedtls_rsa_context *dst, const struct mbedtls_rsa_context *src); /* 0x029eb070 */
int mbedtls_rsa_deduce_primes(struct mbedtls_mpi const *N, struct mbedtls_mpi const *E, struct mbedtls_mpi const *D, struct mbedtls_mpi *P, struct mbedtls_mpi *Q); /* 0x029eb1d0 */
int mbedtls_rsa_deduce_private_exponent(struct mbedtls_mpi const *P, struct mbedtls_mpi const *Q, struct mbedtls_mpi const *E, struct mbedtls_mpi *D); /* 0x029eb4e0 */
int mbedtls_rsa_deduce_crt(const struct mbedtls_mpi *P, const struct mbedtls_mpi *Q, const struct mbedtls_mpi *D, struct mbedtls_mpi *DP, struct mbedtls_mpi *DQ, struct mbedtls_mpi *QP); /* 0x029eb620 */
int mbedtls_rsa_validate_params(const struct mbedtls_mpi *N, const struct mbedtls_mpi *P, const struct mbedtls_mpi *Q, const struct mbedtls_mpi *D, const struct mbedtls_mpi *E, int (*f_rng)(void *, unsigned char *, size_t), void *p_rng); /* 0x029eb708 */
int mbedtls_rsa_validate_crt(const struct mbedtls_mpi *P, const struct mbedtls_mpi *Q, const struct mbedtls_mpi *D, const struct mbedtls_mpi *DP, const struct mbedtls_mpi *DQ, const struct mbedtls_mpi *QP); /* 0x029eba08 */
int mbedtls_internal_sha1_process(struct mbedtls_sha1_context *ctx, const unsigned char data[64]); /* 0x029ebc60 */
int mbedtls_sha1_update_part_0(struct mbedtls_sha1_context *ctx, const unsigned char *input, size_t ilen); /* 0x029ecc90 */
uint32_t mbedtls_sha1_update(uint64_t arg0, uint64_t arg1, uint64_t arg2); /* 0x029ecda0 */
int mbedtls_sha1_finish(struct mbedtls_sha1_context *ctx, unsigned char output[20]); /* 0x029ecdb0 */
int mbedtls_sha1(const unsigned char *input, size_t ilen, unsigned char output[20]); /* 0x029ecec8 */
void mbedtls_sha256_clone(struct mbedtls_sha256_context *dst, const struct mbedtls_sha256_context *src); /* 0x029ecfa8 */
int mbedtls_sha256_starts(struct mbedtls_sha256_context *ctx, int is224); /* 0x029ecff0 */
int mbedtls_sha256_update_part_0(struct mbedtls_sha256_context *ctx, const unsigned char *input, size_t ilen); /* 0x029ed920 */
uint32_t mbedtls_sha256_update(uint64_t arg0, uint64_t arg1, uint64_t arg2); /* 0x029eda40 */
int mbedtls_sha256_finish(struct mbedtls_sha256_context *ctx, unsigned char *output); /* 0x029eda50 */
int mbedtls_sha256(const unsigned char *input, size_t ilen, unsigned char *output, int is224); /* 0x029edb88 */
void mbedtls_sha512_clone(struct mbedtls_sha512_context *dst, const struct mbedtls_sha512_context *src); /* 0x029edd00 */
int mbedtls_sha512_starts(struct mbedtls_sha512_context *ctx, int is384); /* 0x029edd18 */
int mbedtls_internal_sha512_process(struct mbedtls_sha512_context *ctx, const unsigned char data[128]); /* 0x029ede58 */
int mbedtls_sha512_update_part_0(struct mbedtls_sha512_context *ctx, const unsigned char *input, size_t ilen); /* 0x029ee2d8 */
uint32_t mbedtls_sha512_update(uint64_t arg0, uint64_t arg1, uint64_t arg2); /* 0x029ee400 */
int mbedtls_sha512_finish(struct mbedtls_sha512_context *ctx, unsigned char *output); /* 0x029ee410 */
int mbedtls_sha512(const unsigned char *input, size_t ilen, unsigned char *output, int is384); /* 0x029ee558 */
struct mbedtls_sha3_context *keccak_f1600(struct mbedtls_sha3_context *ctx); /* 0x029ee708 */
void mbedtls_sha3_clone(struct mbedtls_sha3_context *dst, const struct mbedtls_sha3_context *src); /* 0x029eea70 */
int mbedtls_sha3_update(struct mbedtls_sha3_context *ctx, const uint8_t *input, size_t ilen); /* 0x029eeb38 */
int mbedtls_sha3_finish(struct mbedtls_sha3_context *ctx, uint8_t *output, size_t olen); /* 0x029eecc8 */
void startup_memory_range_attributes_set(uint64_t start, uint64_t end, uint32_t kind); /* 0x029eef78 */
void startup_initialize_services(void); /* 0x029eefa4 */
void ui_menu_custom_edit_diff_set(uint32_t mapped, uint32_t item, uint32_t code, uint32_t flag); /* 0x029ef588 */
void ui_menu_row_info_read(uint32_t menu_id, uint32_t row_index, struct ui_menu_row_info *info); /* 0x029ef680 */
uint32_t ui_menu_page_info_read(uint32_t menu_id, struct ui_menu_page_info *info); /* 0x029ef7c4 */
uint32_t ui_menu_find_page_info(uint32_t menu_id, uint32_t target_code, struct ui_menu_page_info *info); /* 0x029ef89c */
uint32_t ui_menu_find_row_info(uint32_t menu_id, uint32_t target_code, uint32_t row_index, struct ui_menu_found_row *found); /* 0x029efa8c */
uint64_t ui_menu_record_word(uint32_t menu_id, uint32_t index, uint32_t word); /* 0x029efd98 */
uint64_t ui_menu_record_field(uint32_t menu_id, uint32_t target_code, uint32_t row_key, uint32_t field); /* 0x029efe20 */
uint32_t menu_cursor_row_for_key_forward(uint32_t arg0, uint32_t arg1); /* 0x029f00d4 */
uint32_t menu_cursor_count_children_forward(uint32_t arg0); /* 0x029f0124 */
uint32_t ui_menu_table_entry_value(uint32_t index); /* 0x029f0ed8 */
void ui_menu_node_rows_and_labels_set(struct ui_menu_node *node, uint32_t slot, uint32_t first_build); /* 0x029f4444 */
char *volume_folder_name_text_build(void); /* 0x029f4e28 */
char *slot_label_text_build(uint32_t slot); /* 0x029f4f78 */
void config_3e68_slot_table_build(struct slot_table *out); /* 0x029f56b0 */
void ui_menu_build_value_list_page(void); /* 0x029f5774 */
void ui_menu_build_value_single_page(void); /* 0x029f5918 */
void ui_menu_notify_flag_apply(uint32_t mapped, uint32_t item, uint32_t code, uint32_t flag); /* 0x029f6a70 */
uint32_t ui_list_row_matches_cursor(uint32_t row); /* 0x029f6dac */
uint32_t ui_list_row_differs_from_cursor(uint32_t row); /* 0x029f6e50 */
uint32_t ui_init_arg_0_when_setting_983_le_1(void); /* 0x029f6f28 */
uint32_t ui_custom_slot_group_has_flag(uint32_t group); /* 0x029f6f84 */
uint32_t ui_custom_list_row_read(uint32_t row, struct custom_list_row *out); /* 0x029f719c */
uint32_t ui_custom_slot_any_group_has_flag(void); /* 0x029f7484 */
void ui_custom_slot_record_info(uint32_t number_word, struct custom_slot_info *out); /* 0x029f74c4 */
void ui_custom_slot_selected_info(struct custom_slot_info *out); /* 0x029f7678 */
uint32_t ui_custom_stamp_text_read(struct custom_stamp_text *out); /* 0x029f7cfc */
uint32_t ui_custom_slot_name_read(uint32_t kind, struct custom_slot_name *out); /* 0x029f7fe4 */
uint32_t ui_setting_availability_is_zero(uint32_t arg0, uint32_t arg1); /* 0x029f84ac */
uint32_t ui_value_table_031b1a70_lookup(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e); /* 0x029f8548 */
int32_t ui_menu_grid_nav_steps(uint32_t key); /* 0x029f97f4 */
int32_t ui_menu_grid_preset_steps(void); /* 0x029f9b18 */
uint32_t bit_count_32(uint32_t value); /* 0x029fa234 */
uint32_t ui_setting_8c3_choice_gate(void); /* 0x029fa300 */
uint32_t ui_touch_hit_test(uint32_t code, const void *record, uint32_t *out); /* 0x029fb098 */
uint32_t ui_menu_tree_count_children(uint32_t mode, const struct UiScreen *node, const uint32_t *status); /* 0x029fb834 */
uint32_t ui_menu_cursor_count_children(uint32_t mode); /* 0x029fb8d8 */
uint32_t ui_menu_find_visible_child_index(uint32_t key, const struct UiScreen *node, const uint32_t *status, uint32_t skip_hidden); /* 0x029fb8fc */
uint32_t ui_menu_cursor_row_for_key(uint32_t key, uint32_t skip_hidden); /* 0x029fba0c */
void ui_menu_cursor_save_selection(uint32_t menu_id); /* 0x029fba34 */
uint32_t ui_menu_cursor_step_row(uint32_t key); /* 0x029fbb40 */
uint32_t ui_menu_cursor_move_row_group(uint32_t event, uint32_t key); /* 0x029fbc40 */
uint32_t ui_menu_page_row_key(uint32_t page, uint32_t edge); /* 0x029fc280 */
uint32_t ui_menu_move_by_page(uint32_t code, uint32_t menu_id, uint32_t flag); /* 0x029fc40c */
uint32_t ui_menu_handle_selection(uint32_t event, uint32_t menu_id, uint32_t kind, uint32_t arg3, uint32_t mode, uint32_t row_value); /* 0x029fc874 */
uint32_t ui_menu_dispatch_event(uint32_t event, uint32_t id, uint32_t arg2, uint32_t arg3); /* 0x029fcbc4 */
uint32_t ui_menu_rebuild_visible_rows(uint32_t event, uint32_t level, uint32_t menu_id, uint32_t step_key); /* 0x029fd1e8 */
uint32_t ui_menu_change_level(uint32_t arg0, uint32_t level, uint32_t menu_id, uint32_t arg3, uint32_t arg4); /* 0x029fd5ec */
uint32_t ui_menu_first_selectable_row_key(void); /* 0x029fd7c4 */
uint32_t ui_menu_last_selectable_row_key(void); /* 0x029fd818 */
uint32_t ui_touch_swipe_direction_code(uint32_t code, const struct UiSwipeRecord *swipe); /* 0x029fd878 */
uint32_t ui_touch_gesture_code(uint32_t code, const void *record); /* 0x029fdd20 */
int32_t ui_screen_find_path(const struct UiScreen *screen, uint32_t event, uint32_t depth); /* 0x029fded4 */
void ui_key_press_until(uint32_t code, int32_t (*done)(void)); /* 0x029fe04c */
void ui_key_press_until_nav_changes(uint32_t code, uint32_t delay_ms, uint32_t retries); /* 0x029fe0d0 */
int32_t ui_nav_select_value(uint32_t event, uint32_t argument); /* 0x029fe690 */
int32_t ui_command_request(const char *topic, const char *event_text, const char *argument_text); /* 0x029fe8bc */
int32_t ui_dispatch_machine_event(uint32_t machine_id); /* 0x029fff54 */
uint32_t ui_event_machine0_select_mode_dispatch(void); /* 0x02a002d4 */
void ui_event_machine1_select_mode_dispatch(void); /* 0x02a01300 */
void ui_event_machine2_select_mode_dispatch(void); /* 0x02a013ec */
void ui_event_machine3_select_mode_dispatch(void); /* 0x02a014e4 */
void ui_event_machine5_select_mode_dispatch(void); /* 0x02a016cc */
void ui_event_machine7_select_mode_dispatch(void); /* 0x02a018b8 */
int32_t ui_event_08_select_mode_dispatch(void); /* 0x02a019a8 */
int32_t ui_event_09_select_mode_dispatch(void); /* 0x02a01b6c */
int32_t ui_event_0a_select_mode_dispatch(void); /* 0x02a01cb8 */
int32_t ui_event_0b_select_mode_dispatch(void); /* 0x02a02104 */
int32_t ui_event_0c_select_mode_dispatch(void); /* 0x02a02384 */
uint32_t ui_event_d_select_mode_dispatch(void); /* 0x02a02bdc */
int32_t ui_event_0e_select_mode_dispatch(void); /* 0x02a02cf4 */
uint32_t ui_event_f_select_mode_dispatch(void); /* 0x02a0306c */
uint32_t ui_event_10_select_mode_dispatch(void); /* 0x02a032a0 */
uint32_t ui_event_11_select_mode_dispatch(void); /* 0x02a03444 */
uint32_t ui_event_12_select_mode_dispatch(void); /* 0x02a03774 */
uint32_t ui_event_13_select_mode_dispatch(void); /* 0x02a03dc8 */
uint32_t ui_event_14_select_mode_dispatch(void); /* 0x02a03f28 */
int32_t ui_event_15_select_mode_dispatch(void); /* 0x02a04174 */
int32_t ui_event_16_select_mode_dispatch(void); /* 0x02a04c20 */
int32_t ui_event_17_select_mode_dispatch(void); /* 0x02a04e90 */
int32_t ui_event_18_select_mode_dispatch(void); /* 0x02a050ec */
int32_t ui_event_19_select_mode_dispatch(void); /* 0x02a054b0 */
int32_t ui_event_1a_select_mode_dispatch(void); /* 0x02a05920 */
int32_t ui_event_1b_select_mode_dispatch(void); /* 0x02a05b28 */
int32_t ui_event_1c_select_mode_dispatch(void); /* 0x02a05d04 */
int32_t ui_machine_1d_select_event_dispatch(void); /* 0x02a06a64 */
int32_t ui_machine_1e_select_event_dispatch(void); /* 0x02a07880 */
int32_t ui_machine_1f_select_event_dispatch(void); /* 0x02a0795c */
int32_t ui_machine_20_select_event_dispatch(void); /* 0x02a07a38 */
uint32_t ui_event_21_select_mode_dispatch(void); /* 0x02a07b70 */
int32_t ui_machine_22_select_event_dispatch(void); /* 0x02a07c38 */
uint32_t ui_event_24_select_mode_dispatch(void); /* 0x02a07da4 */
int32_t ui_machine_26_select_event_dispatch(void); /* 0x02a07eec */
int32_t ui_machine_27_select_event_dispatch(void); /* 0x02a07f44 */
int32_t ui_machine_28_select_event_dispatch(void); /* 0x02a08218 */
int32_t ui_machine_29_select_event_dispatch(void); /* 0x02a08318 */
uint32_t ui_event_2a_select_mode_dispatch(void); /* 0x02a083bc */
uint32_t ui_event_30_select_mode_dispatch(void); /* 0x02a08c54 */
uint32_t ui_event_31_select_mode_dispatch(void); /* 0x02a08dd0 */
uint32_t ui_event_34_select_mode_dispatch(void); /* 0x02a095e8 */
int32_t ui_machine_55_event_dispatch(void); /* 0x02a099b8 */
int32_t ui_event_38_select_mode_dispatch(void); /* 0x02a0b3e4 */
int32_t ui_event_39_select_mode_dispatch(void); /* 0x02a0b8a8 */
int32_t ui_event_3a_select_mode_dispatch(void); /* 0x02a0bf3c */
uint32_t ui_machine_59_event_dispatch(void); /* 0x02a0c71c */
uint32_t ui_machine_60_event_dispatch(void); /* 0x02a0ccc0 */
uint32_t ui_machine_61_event_dispatch(void); /* 0x02a0d1cc */
uint32_t ui_machine_62_event_dispatch(void); /* 0x02a0d784 */
int32_t ui_machine_63_event_dispatch(void); /* 0x02a0e10c */
int32_t ui_machine_64_event_dispatch(void); /* 0x02a0e79c */
int32_t ui_machine_65_event_dispatch(void); /* 0x02a0ed60 */
uint32_t ui_machine_66_event_dispatch(void); /* 0x02a0f3f8 */
uint32_t ui_machine_67_event_dispatch(void); /* 0x02a0fb38 */
uint32_t ui_machine_68_event_dispatch(void); /* 0x02a108cc */
uint32_t ui_machine_46_event_dispatch(void); /* 0x02a109ec */
int32_t ui_event_47_select_mode_dispatch(void); /* 0x02a13e2c */
uint32_t ui_select_machine_state_and_dispatch(void); /* 0x02a15264 */
uint32_t ui_event_4a_select_mode_dispatch(void); /* 0x02a16a08 */
int32_t ui_event_machine76_select_mode_dispatch(void); /* 0x02a173dc */
uint32_t ui_event_5e_select_mode_dispatch(void); /* 0x02a1c28c */
uint32_t ui_event_5f_select_mode_dispatch(void); /* 0x02a1dfb8 */
uint32_t ui_event_66_select_mode_dispatch(void); /* 0x02a20854 */
int32_t ui_event_6b_select_mode_dispatch(void); /* 0x02a21a0c */
uint32_t ui_event_6f_select_mode_dispatch(void); /* 0x02a22880 */
int32_t ui_event_73_select_mode_dispatch(void); /* 0x02a234c0 */
uint32_t ui_event_7a_select_mode_dispatch(void); /* 0x02a24840 */
uint32_t ui_event_machine80_select_mode_dispatch(void); /* 0x02a25e24 */
uint32_t ui_event_8c_select_mode_dispatch(void); /* 0x02a280a8 */
uint32_t ui_event_9c_select_mode_dispatch(void); /* 0x02a2b2b8 */
int32_t ui_event_a2_select_mode_dispatch(void); /* 0x02a2cb94 */
int32_t ui_event_a8_select_mode_dispatch(void); /* 0x02a2d2f0 */
int32_t ui_event_af_select_mode_dispatch(void); /* 0x02a2e3e0 */
int32_t ui_event_b9_select_mode_dispatch(void); /* 0x02a2fe94 */
int32_t ui_event_bb_select_mode_dispatch(void); /* 0x02a30218 */
int32_t ui_event_c4_select_mode_dispatch(void); /* 0x02a32d44 */
uint32_t ui_event_ce_select_mode_dispatch(void); /* 0x02a33a48 */
int32_t ui_event_d5_select_mode_dispatch(void); /* 0x02a342b0 */
uint32_t ui_top_default_state3(void); /* 0x02a39b40 */
int32_t ui_dps_abort_job(void); /* 0x02a3a838 */
int32_t ui_dps_continue_job(void); /* 0x02a3a9e4 */
int32_t ui_playback_dps_deinit(void); /* 0x02a3aa78 */
int32_t ui_ptp_deinit(void); /* 0x02a3ab0c */
uint32_t ui_state_ptp_init(void); /* 0x02a3ab9c */
int32_t ui_playback_dps_init(void); /* 0x02a3ac94 */
int32_t ui_dps_start_job(void); /* 0x02a3ad44 */
uint32_t ui_state_playback_select_dpof(void); /* 0x02a3add8 */
uint32_t ui_state_playback_deinit(void); /* 0x02a3b2e8 */
uint32_t ui_playback_dpof_all(void); /* 0x02a3ca3c */
int32_t ui_playback_movie_action_8e(void); /* 0x02a3d4e4 */
uint32_t playback_protect_request_dispatch(void); /* 0x02a3dc1c */
void playback_select_request_dispatch_flag1(void); /* 0x02a3e6a0 */
void playback_select_request_dispatch_flag_minus1(void); /* 0x02a3e974 */
uint32_t playback_select_request_dispatch(void); /* 0x02a3ec4c */
void playback_select_request_dispatch_flag3(void); /* 0x02a3eed0 */
void playback_select_request_dispatch_flag0(void); /* 0x02a3f154 */
void playback_select_request_dispatch_flag_max(void); /* 0x02a3f46c */
void playback_select_request_dispatch_noclear(void); /* 0x02a3f788 */
void playback_select_request_dispatch_setting_983(void); /* 0x02a3f9fc */
void playback_select_request_dispatch_flag_global(void); /* 0x02a3fca8 */
uint32_t ui_state_playback_select(void); /* 0x02a3ff88 */
void ui_state_playback_navigate(void); /* 0x02a40120 */
int32_t ui_playback_still(void); /* 0x02a40dc8 */
uint32_t playback_still_request_dispatch(void); /* 0x02a413d0 */
uint32_t playback_trimming_request_dispatch(void); /* 0x02a42e10 */
void playback_trimming_request_code_3e(void); /* 0x02a42eb4 */
void playback_trimming_request_from_setting(void); /* 0x02a42f58 */
uint32_t ui_category_2030000_mode_805f_result(void); /* 0x02a4392c */
int32_t ui_machine_23_action_5(void); /* 0x02a44a28 */
int32_t ui_shooting_connect_mode_change(void); /* 0x02a459c0 */
int32_t ui_setup_display_entry(void); /* 0x02a4a440 */
int32_t ui_machine_34_action_3(void); /* 0x02a4a67c */
uint32_t ui_state_sys_deinit(void); /* 0x02a4a6b0 */
int32_t ui_state_sys_power(void); /* 0x02a4a884 */
int32_t ui_update_deinit_action(void); /* 0x02a4aed4 */
uint32_t ui_state_update_init(void); /* 0x02a4af80 */
int32_t ui_update_start_action(void); /* 0x02a4b0e0 */
int32_t ui_update_write_action(void); /* 0x02a4b170 */
int32_t ui_vendor_deinit_action(void); /* 0x02a4b2fc */
int32_t ui_vendor_init_action(void); /* 0x02a4b394 */
int32_t ui_select_cleanup_event_return_minus_1(void); /* 0x02a50e80 */
uint32_t ui_menu_enqueue_150_event_3(void); /* 0x02a5947c */
uint32_t ui_menu_node_90a_row_dispatch(void); /* 0x02a5a63c */
int32_t ui_u_route_state55_pipeline_status86(void); /* 0x02a5fb64 */
uint32_t ui_playback_movie_action_35(void); /* 0x02a6fe80 */
int32_t status_gate62_mode_step(void); /* 0x02ae7ba8 */
int32_t status_gate62_step(void); /* 0x02ae7f0c */
int32_t status_gate62_clear9(void); /* 0x02ae8464 */
int32_t bb313c_status_step(void); /* 0x02ae8858 */
int32_t bb313c_gate_step(void); /* 0x02ae8fa8 */
int32_t gate62_flag_probe(void); /* 0x02ae957c */
int32_t gate62_c38da0_step(void); /* 0x02ae9ef8 */
int32_t c38da0_gate62_bac1c8(void); /* 0x02aeb298 */
int32_t c38da0_cd3c_step(void); /* 0x02aeb5ec */
int32_t gate62_0113510c_status(void); /* 0x02aeb7ec */
int32_t mode_gate_status(void); /* 0x02aebd28 */
int32_t bf2ec0_d230_status(void); /* 0x02aed0d4 */
int32_t gate_mode_status(void); /* 0x02aee788 */
int32_t gate62_d_status(void); /* 0x02aee900 */
int32_t blk_copy_029ff098_dispatch(void); /* 0x02af0f84 */
int32_t status_4b7_step(void); /* 0x02af4404 */
int32_t status_461_step(void); /* 0x02af46bc */
int32_t status_b7_step(void); /* 0x02af4b08 */
int32_t code150_gate_status(void); /* 0x02af4cc4 */
int32_t chain118_status_tail(void); /* 0x02af4dcc */
int32_t chain_a_status_tail(void); /* 0x02af4f00 */
int32_t chain141_status_tail(void); /* 0x02af5138 */
int32_t c384b0_gate_minus1(void); /* 0x02af5510 */
int32_t code0a_71_168_status(void); /* 0x02af5568 */
int32_t t153_156_log_0e(void); /* 0x02afbf30 */
int32_t c384b0_chain_cd44(void); /* 0x02b00564 */
int32_t c384b0_chain_6_8(void); /* 0x02b00e30 */
int32_t c384b0_011335ec_probe(void); /* 0x02b00fcc */
int32_t c7b250_status_0x72a(void); /* 0x02b0154c */
int32_t c384b0_c41a58_gate(void); /* 0x02b05390 */
int32_t c500b4_status_0736(void); /* 0x02b05fcc */
int32_t c384b0_c500b4_463(void); /* 0x02b06528 */
int32_t v4_01134a00_status_b(void); /* 0x02b09a88 */
int32_t v4_01134a00_status_c(void); /* 0x02b09c34 */
int32_t status38_clear(void); /* 0x02b0d0fc */
int32_t mode5_6_c31b50(void); /* 0x02b0d9f8 */
int32_t cd4c_gate_status_0a(void); /* 0x02b0db50 */
void playback_copy_request_code_53(void); /* 0x02b3f764 */
void playback_copy_request_code_54(void); /* 0x02b3f8ec */
void playback_copy_request_mode_55_57(void); /* 0x02b3f9d4 */
void playback_copy_request_mode_56_57(void); /* 0x02b3fad0 */
void playback_photobook_request_code_45(void); /* 0x02b4d37c */
void playback_photobook_request_code_76(void); /* 0x02b4d5e8 */
void playback_photobook_request_code_76_restore(void); /* 0x02b4d794 */
void playback_photobook_request_code_1e(void); /* 0x02b4d874 */
void ui_state_playback_enter(void); /* 0x02b4d958 */
uint32_t playback_highlight_request(void); /* 0x02b5b068 */
int32_t playback_histogram_request(void); /* 0x02b5b14c */
int32_t code106_932_c1f158(void); /* 0x02b5cbac */
uint32_t ui_playback_raw_convert(void); /* 0x02b5e8c8 */
uint32_t playback_still_anime_request(void); /* 0x02b5f7f0 */
uint32_t playback_still_anime_record_request(void); /* 0x02b5fc88 */
uint32_t ui_playback_multi_select(void); /* 0x02b62958 */
int32_t record_dust_reduction_setup(void); /* 0x02b642a0 */
int32_t record_dust_reduction_power_on(void); /* 0x02b64334 */
void ui_playback_voice(void); /* 0x02b6e4ac */
void ui_playback_wlanb_control(void); /* 0x02b75370 */
void ui_playback_wlanb_state_dispatch(void); /* 0x02b755d0 */
void ui_playback_wlanb_ftp_control(void); /* 0x02b75850 */
void ui_playback_wlanb_frameio_control(void); /* 0x02b75af4 */
void ui_playback_dbsearch(void); /* 0x02b9f104 */
void ui_playback_heif_convert(void); /* 0x02ba2874 */
void ui_system_initialize(void); /* 0x02ba5334 */
void ui_command_sys_poweroff(void); /* 0x02ba53f0 */
void ui_command_sys_syspower_off(void); /* 0x02ba5418 */
void ui_command_setup_format_exe_with_args(uint32_t arg0); /* 0x02ba5440 */
void ui_sys_format(uint32_t medium); /* 0x02ba5468 */
void ui_command_sys_sleep_mode(void); /* 0x02ba55bc */
void ui_sys_dsc_sleep(void); /* 0x02ba55e4 */
uint32_t ui_xlr_rec_setparam_update(void); /* 0x02ba5d10 */
void ui_command_chg_batt(void); /* 0x02ba6534 */
int32_t ui_sys_start_timer(uint32_t id, uint32_t ms, void (*callback)(void), uint32_t slot); /* 0x02ba6e50 */
int32_t ui_sys_stop_timer(uint32_t slot); /* 0x02ba6f30 */
void ui_sys_stop_timers(void); /* 0x02ba7e90 */
uint32_t ui_timer_slot_is_set(uint32_t timer); /* 0x02ba81c8 */
int32_t ui_sys_selftimer_led(uint32_t mode, uint32_t count); /* 0x02ba81f0 */
int32_t ui_sys_background(uint32_t value); /* 0x02ba8370 */
void ui_command_update_upd_select(void); /* 0x02ba9580 */
void ui_command_update_upd_cancel(void); /* 0x02ba9620 */
void ui_command_update_upd_exe(void); /* 0x02ba9648 */
void ui_flash_ext_type_apply(void); /* 0x02ba9a68 */
void ui_store_status_kind_and_value_pair(uint32_t kind, uint32_t first_value, uint32_t second_value); /* 0x02bab600 */
int32_t ui_sys_chroma(uint32_t channel, uint32_t chroma); /* 0x02bab7d4 */
void ui_sys_folder_create_or_select(int32_t operation); /* 0x02babec4 */
void ui_sys_evf_blackinsert(void); /* 0x02bac268 */
void ui_sys_tilt_state_notify(void); /* 0x02bac324 */
uint32_t ui_display_state_kind(uint32_t kind); /* 0x02bac424 */
int32_t ui_sys_disp_rotate(void); /* 0x02bac48c */
void ui_command_setup_network_test_exe_with_args(uint32_t arg0, uint32_t arg1); /* 0x02bad78c */
void ui_command_setup_network_test_abort_with_args(uint32_t arg0); /* 0x02bad7b4 */
void ui_update_spt_join(void); /* 0x02bad968 */
uint32_t ui_setting_for_key_or_default(uint32_t arg0); /* 0x02bb2710 */
void ui_command_rec_cwb_area_move_with_args(uint32_t arg0); /* 0x02bb2f00 */
void ui_command_rec_af_area_move_with_args(uint32_t arg0); /* 0x02bb2fe0 */
void ui_command_rec_af_area_commit(void); /* 0x02bb3048 */
void ui_command_rec_mf_area_move_with_args(uint32_t arg0); /* 0x02bb31f8 */
void ui_command_rec_mf_area_commit(void); /* 0x02bb38b8 */
void ui_command_rec_mf_abort(void); /* 0x02bb3ad8 */
void ui_command_rec_seq_mf_abort_release(void); /* 0x02bb3b00 */
void ui_command_rec_pinp(void); /* 0x02bb3d34 */
void ui_command_rec_ttl_flash_with_args(uint32_t arg0); /* 0x02bb524c */
void ui_command_rec_one_push_af(void); /* 0x02bb529c */
void ui_command_rec_still_abort(void); /* 0x02bb5364 */
void ui_command_rec_postview_abort(void); /* 0x02bb538c */
void ui_command_rec_multiexpo_prevexit_with_args(uint32_t arg0); /* 0x02bb53b4 */
void ui_command_rec_3d_prevexit(void); /* 0x02bb53dc */
void ui_command_rec_expo_abort(void); /* 0x02bb5404 */
void ui_command_rec_shot_continuous_abort(void); /* 0x02bb542c */
void ui_command_rec_shot_cont_force_abort(void); /* 0x02bb547c */
void ui_command_rec_keep_image_abort(void); /* 0x02bb54cc */
void ui_command_rec_movie_abort(void); /* 0x02bb551c */
void ui_command_rec_s1_with_args(void); /* 0x02bb556c */
void ui_command_rec_s1off_with_args(uint32_t arg0); /* 0x02bb5594 */
void ui_command_rec_movingbody_lockoff(void); /* 0x02bb575c */
void ui_command_rec_rgb_histogram(int32_t param_1); /* 0x02bb5784 */
void ui_command_rec_3d_level(void); /* 0x02bb57d0 */
int32_t ui_initialize_record_image_service(void); /* 0x02bb57f8 */
void ui_post_rec_abort_request(void); /* 0x02bb5f50 */
void rec_levermf_change_speed(void); /* 0x02bb6108 */
void ui_rec_abort_mf(void); /* 0x02bb61f4 */
void ui_input_refresh_ccd_raw(void); /* 0x02bb7358 */
void ui_post_rec_view_request(void); /* 0x02bb7548 */
void ui_post_rec_move_chase_request(void); /* 0x02bb767c */
uint32_t ui_rec_setparam(void); /* 0x02bb8b18 */
void ui_apply_super_resolution_zoom_setting(void); /* 0x02bb8eb8 */
void ui_apply_expand_mag_settings(void); /* 0x02bb9004 */
void ui_apply_mf_assist_settings(void); /* 0x02bb92a0 */
void ui_clear_input_setting_if_set(uint32_t bit); /* 0x02bb9f6c */
void ui_enqueue_execution_command(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4, uint32_t arg5, uint32_t arg6, uint32_t arg7); /* 0x02bbab54 */
void ui_command_rec_cont_mf_stop(void); /* 0x02bbc4e4 */
int32_t ui_cancel_timer30(void); /* 0x02bbc768 */
int32_t ui_start_record_direction_refresh_timer(void); /* 0x02bbc9d0 */
void ui_event_8031_805e_handler(uint32_t event_id); /* 0x02bbce60 */
void record_clear_self_timer_countdown_finished(void); /* 0x02bbd2f0 */
void ui_reconcile_record_capture_timer_state(void); /* 0x02bbe1fc */
void ui_submit_active_record_group_transition(void); /* 0x02bbf534 */
void record_charge_flash_flg_update(void); /* 0x02bbf5dc */
void ui_notify_record_drive_mode_change(uint32_t new_mode, uint32_t old_mode); /* 0x02bbfbec */
void ui_selftimer_handle_event(uint32_t event); /* 0x02bbfe80 */
void ui_command_rec_cont_zoom_with_args(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x02bc07e4 */
void ui_command_rec_cont_zoom_change_speed_with_args(uint32_t arg0); /* 0x02bc080c */
void ui_command_rec_zoom_stop(void); /* 0x02bc0988 */
void ui_command_rec_seq_zoom_abort_release(void); /* 0x02bc1148 */
uint32_t ui_check_setting_0x62_clear(void); /* 0x02bc13d4 */
void ui_command_rec_red_eye_abort(void); /* 0x02bc25dc */
void ui_command_rec_movie_shot_still(void); /* 0x02bc325c */
void ui_post_rec_del_request(void); /* 0x02bc3ab0 */
void ui_command_rec_pclvimg_get_img(void); /* 0x02bc41ec */
void ui_command_shooting_connect_still_with_args(uint32_t arg0); /* 0x02bc43e8 */
uint32_t ui_select_state_value_by_category(void); /* 0x02bc4a9c */
_Bool ui_input_lcd_evf_mode_gate(void); /* 0x02bc6098 */
uint32_t ui_sleep_extra_word(void); /* 0x02bc6da4 */
void ui_handle_record_selftimer_event(uint32_t event); /* 0x02bc7888 */
_Bool setting_14e_check(uint32_t arg0); /* 0x02bc8510 */
void ui_rec_route_message(uint32_t message); /* 0x02bca0e8 */
void ui_rec_finder_zoom_message(uint32_t message); /* 0x02bca738 */
int32_t ui_setting_8d1_map(uint32_t arg0); /* 0x02bcc624 */
void af_focus_event_805e_805f(uint32_t code); /* 0x02bcd7f0 */
void af_display_event_8031_805e(uint32_t code); /* 0x02bcdad8 */
void ui_command_rec_flash_model(void); /* 0x02bcdbf8 */
uint32_t af_event_gate(uint32_t code); /* 0x02bcde0c */
_Bool ui_setting_703_flow(void); /* 0x02bce180 */
void af_result_status_event(uint32_t code); /* 0x02bce3fc */
uint32_t ui_rec_state_gate(void); /* 0x02bd28a4 */
void ui_post_rec_focus_pos_store_request(void); /* 0x02bd3854 */
uint32_t ui_on_setting_8031_refresh_direction(uint32_t code); /* 0x02bd399c */
uint32_t ui_setting_618_availability_gate(void); /* 0x02bd44ec */
uint32_t packed_point_distance_u32(uint64_t point_a, uint64_t point_b); /* 0x02bd49e8 */
void ui_timer_restart_slot_104(void); /* 0x02bd54b4 */
void ui_subject_select_by_direction(uint32_t direction_code); /* 0x02bd624c */
uint32_t ui_setting_8c3_87f_881_gate(void); /* 0x02bd7338 */
void ui_handle_record_input_policy_event(uint32_t event); /* 0x02bdb514 */
void ui_command_rec_develop_raw_custom_setting_with_args(uint32_t arg0, uint32_t arg1); /* 0x02bdbba4 */
void ui_dispatch_mapped_record_event(uint32_t setting, uint32_t key); /* 0x02bdda64 */
void uvcuac_device_connection_event(void); /* 0x02bde520 */
void ui_settings_record_4ae_4c2_4c3_4c4(void); /* 0x02bde724 */
void ui_settings_triple_684_686(void); /* 0x02bde7cc */
void ui_menu_command_32(uint32_t arg0); /* 0x02be5780 */
int32_t ui_fn_button_execute_function(uint32_t param_1); /* 0x02be58b8 */
int32_t ui_rec_deinit(void); /* 0x02be88d8 */
uint32_t ui_setting_find_mode_flag(void); /* 0x02bea92c */
void ptp_text_append_setting_value_a(char *text, uint32_t setting_id); /* 0x02bedd20 */
void ptp_text_append_setting_value_b(char *text, uint32_t setting_id); /* 0x02bedd8c */
uint32_t ptp_prop_setting_index_from_code(uint32_t code); /* 0x02beddf8 */
int32_t ptp_prop_setting_value_code(uint32_t index, uint32_t id); /* 0x02bede34 */
uint32_t ptp_text_write_digits(char *out, uint32_t value, uint32_t base); /* 0x02bedea4 */
void usb_post_prop_pair(uint32_t arg0, uint32_t arg1); /* 0x02bee8ac */
uint32_t ptp_property_code_in_list(void); /* 0x02beeec0 */
uint32_t ptp_prop_slot_state_code(void); /* 0x02bf0640 */
uint32_t ptp_ratio_1024_div_span(uint32_t sel, uint32_t value, uint32_t fast); /* 0x02bf1ebc */
uint32_t ptp_ratio_1024_mul_offset(uint32_t sel, uint32_t value, uint32_t fast); /* 0x02bf1fb4 */
uint32_t ptp_ratio_1024_div(uint32_t sel, uint32_t value, uint32_t fast); /* 0x02bf2094 */
uint32_t ptp_ratio_1024_mul(uint32_t sel, uint32_t value, uint32_t fast); /* 0x02bf25f8 */
void ptp_data_put_string(uint32_t *param_1, uint8_t *param_2); /* 0x02bf2704 */
void ptp_prop_image_size_put(uint32_t *out); /* 0x02bf27c0 */
void ptp_prop_datetime_put(uint32_t *out); /* 0x02bf2914 */
void ptp_prop_ratio_text_put(uint32_t *out); /* 0x02bf29e4 */
void ptp_prop_setting_text_997_put(uint32_t *out); /* 0x02bf2aac */
void ptp_prop_signed_triple_string_put(uint32_t *out, uint32_t *second, uint8_t *third); /* 0x02bf2bec */
void ptp_prop_values_text_471_put(uint32_t *out); /* 0x02bf32e4 */
void ptp_prop_values_text_480_put(uint32_t *out); /* 0x02bf33c4 */
void ptp_prop_setting_text_9e3_put(uint32_t *out); /* 0x02bf34a4 */
void ptp_prop_setting_text_9e2_tail_put(uint32_t *out); /* 0x02bf34f8 */
void ptp_prop_values_pair_text_put(uint32_t *out); /* 0x02bf354c */
void ptp_prop_text_triple_put(uint32_t *out); /* 0x02bf36d0 */
void ptp_prop_slot_values_text_put(uint32_t *out); /* 0x02bf384c */
void ptp_prop_halfword_list_text_put(uint32_t *out); /* 0x02bf3c9c */
void ptp_prop_pair_text_put(uint32_t *out); /* 0x02bf3e0c */
void ptp_prop_config_bytes_text_put(uint32_t *out); /* 0x02bf3ed0 */
void ptp_property_get_d186(uint32_t *out); /* 0x02bf3f64 */
void ptp_property_get_d187(uint32_t *out); /* 0x02bf4020 */
void ptp_property_get_d17e(uint32_t *out, uint32_t *second); /* 0x02bf40dc */
uint32_t ptp_property_get_d18b(uint32_t *out); /* 0x02bf431c */
void ptp_property_get_d226(uint32_t *out); /* 0x02bf442c */
void ptp_property_get_d18d_d263(uint32_t *out); /* 0x02bf45b0 */
void ptp_property_get_d241(uint32_t *out, uint32_t *second); /* 0x02bf4628 */
void ptp_property_get_d1b0(uint32_t *out); /* 0x02bf46a8 */
void ptp_property_get_d233(uint32_t *out); /* 0x02bf4784 */
void ptp_property_get_d264(uint32_t *out); /* 0x02bf4848 */
void ptp_property_get_d266(uint32_t *out); /* 0x02bf4904 */
void ptp_property_get_d292(uint32_t *out); /* 0x02bf49d4 */
void ptp_data_put_u8(uint32_t *param_1, uint8_t param_2); /* 0x02bf4af8 */
void ptp_data_put_u16(uint32_t *cursor, uint32_t value); /* 0x02bf4b44 */
void ptp_property_get_5007_d240(uint32_t *out); /* 0x02bf4e20 */
void ptp_property_get_d020(uint32_t *out); /* 0x02bf5478 */
void ptp_property_get_d20a(uint32_t *out); /* 0x02bf5754 */
void ptp_property_get_d171(uint32_t *out); /* 0x02bf5824 */
void ptp_prop_get_drange(uint64_t arg0); /* 0x02bf59d8 */
void ptp_property_get_500a(uint32_t *out); /* 0x02bf5a44 */
void ptp_put_row_datetime(const struct ptp_property_row *row); /* 0x02bf5aa4 */
void ptp_prop_get_sharpness(uint64_t arg0); /* 0x02bf5b1c */
void ptp_property_get_500e(uint32_t *out); /* 0x02bf5bf4 */
void ptp_prop_get_contrast(uint64_t arg0); /* 0x02bf600c */
void ptp_prop_get_highlight_tone(uint64_t arg0); /* 0x02bf6078 */
void ptp_prop_get_shadow_tone(uint64_t arg0); /* 0x02bf60e4 */
void ptp_property_get_d209(uint32_t *out); /* 0x02bf6604 */
void ptp_property_get_d017(uint32_t *out); /* 0x02bf677c */
void ptp_put_row_steps(const struct ptp_property_row *row); /* 0x02bf67c8 */
void ptp_property_get_d21d(uint32_t *out); /* 0x02bf68f4 */
void ptp_property_get_d224(uint32_t *out); /* 0x02bf69cc */
void ptp_prop_get_film_simulation(uint64_t arg0); /* 0x02bf6cb4 */
void ptp_property_get_d018(uint32_t *out); /* 0x02bf6d9c */
void ptp_property_get_d170(uint32_t *out); /* 0x02bf6eb0 */
void ptp_property_get_d20e(uint32_t *out); /* 0x02bf6fc4 */
void ptp_property_get_d153(uint32_t *out); /* 0x02bf6ff4 */
void ptp_put_row_d153(const struct ptp_property_row *row); /* 0x02bf7040 */
void ptp_property_get_d156(uint32_t *out); /* 0x02bf70bc */
void ptp_property_get_d02a_d02b_d02d_501c(uint32_t *out); /* 0x02bf7184 */
void ptp_property_get_d01b(uint32_t *out); /* 0x02bf73a4 */
void ptp_prop_get_noise_reduction(uint64_t arg0); /* 0x02bf7474 */
void ptp_property_get_d021(uint32_t *out); /* 0x02bf75b8 */
void ptp_property_get_d025(uint32_t *out); /* 0x02bf7628 */
void ptp_property_get_d026(uint32_t *out); /* 0x02bf76bc */
void ptp_property_get_d023(uint32_t *out); /* 0x02bf7a54 */
void ptp_property_get_d024(uint32_t *out); /* 0x02bf7b30 */
void ptp_property_get_d210(uint32_t *out); /* 0x02bf7ba0 */
void ptp_prop_get_color(uint64_t arg0); /* 0x02bf7bd0 */
void ptp_property_get_d10a(uint32_t *out); /* 0x02bf7ebc */
void ptp_property_get_d10b(uint32_t *out); /* 0x02bf7f2c */
void ptp_property_get_d351(uint32_t *out); /* 0x02bf81d8 */
void ptp_property_get_d34a(uint32_t *out); /* 0x02bf8838 */
void ptp_property_get_d33f(uint32_t *out); /* 0x02bf8a0c */
void ptp_put_row_config_text(const struct ptp_property_row *row); /* 0x02bf8c14 */
void ptp_property_get_d363(uint32_t *out); /* 0x02bf8dcc */
void ptp_property_get_d158(uint32_t *out); /* 0x02bf91a8 */
void ptp_property_get_d159(uint32_t *out); /* 0x02bf9308 */
void ptp_property_get_d201(uint32_t *out); /* 0x02bf95b0 */
void ptp_property_get_d343(uint32_t *out); /* 0x02bf99f4 */
void ptp_property_get_d344(uint32_t *out); /* 0x02bf9aa4 */
void ptp_property_get_d346(uint32_t *out); /* 0x02bf9b58 */
void ptp_property_get_d38c(uint32_t *out); /* 0x02bf9e30 */
void ptp_property_get_d205(uint32_t *out); /* 0x02bf9f60 */
void ptp_property_get_d115(uint32_t *out); /* 0x02bf9fb8 */
void ptp_property_get_d116(uint32_t *out); /* 0x02bfa040 */
void ptp_property_get_d323(uint32_t *out); /* 0x02bfa134 */
void ptp_property_get_d231(uint32_t *out); /* 0x02bfa27c */
void ptp_property_get_d222_d223(uint32_t *out); /* 0x02bfa354 */
void ptp_prop_get_wide_drange(uint64_t arg0); /* 0x02bfa39c */
void ptp_property_get_d02f(uint32_t *out); /* 0x02bfa408 */
void ptp_prop_get_clarity(uint64_t arg0); /* 0x02bfa540 */
void ptp_property_get_d036(uint32_t *out); /* 0x02bfa78c */
void ptp_property_get_d037(uint32_t *out); /* 0x02bfa9b0 */
void ptp_prop_get_black_tone(uint64_t arg0); /* 0x02bfae3c */
void ptp_property_get_d304(uint32_t *out); /* 0x02bfaea8 */
void ptp_property_get_d307(uint32_t *out); /* 0x02bfaf18 */
void ptp_property_get_d1bd(uint32_t *out); /* 0x02bfafb8 */
void ptp_property_get_d1b6(uint32_t *out); /* 0x02bfb028 */
void ptp_put_row_d1b6(const struct ptp_property_row *row); /* 0x02bfb0a8 */
void ptp_property_get_d359(uint32_t *out); /* 0x02bfb214 */
void ptp_property_get_d16e(uint32_t *out); /* 0x02bfb5c4 */
void ptp_property_get_d16f(uint32_t *out); /* 0x02bfb63c */
uint32_t ptp_property_get_d18a(uint32_t *out, uint32_t flag); /* 0x02bfb734 */
void ptp_property_get_d227(uint32_t *out); /* 0x02bfbd7c */
void ptp_property_get_d18f(uint32_t *out); /* 0x02bfc31c */
void ptp_property_get_d18e(uint32_t *out); /* 0x02bfc51c */
void ptp_property_get_d18c(uint32_t *out); /* 0x02bfc5cc */
void ptp_property_get_d195(uint32_t *out); /* 0x02bfc644 */
void ptp_property_get_d19c(uint32_t *out); /* 0x02bfc788 */
void ptp_property_get_d22d(uint32_t *out, uint32_t *second); /* 0x02bfc7e4 */
void ptp_property_get_d229(uint32_t *out); /* 0x02bfc954 */
void ptp_property_get_d22a(uint32_t *out); /* 0x02bfcb88 */
void ptp_property_get_d22b(uint32_t *out); /* 0x02bfccec */
void ptp_property_get_d22c(uint32_t *out); /* 0x02bfce50 */
void ptp_property_get_d23b(uint32_t *out); /* 0x02bfde4c */
void ptp_property_get_d246_d247(uint32_t *out); /* 0x02bfdf4c */
void ptp_property_get_d24b_d24c_d24d(uint32_t *out); /* 0x02bfdfc8 */
void ptp_property_get_d248_d249_d24e(uint32_t *out); /* 0x02bfe05c */
void ptp_property_get_d252_d253(uint32_t *out); /* 0x02bfe194 */
void ptp_property_get_500d(uint32_t *out, uint32_t *second); /* 0x02bfe988 */
void ptp_property_get_500f_d242(uint32_t *out); /* 0x02bfef20 */
void ptp_property_get_d212(uint32_t *out); /* 0x02bff388 */
void ptp_property_get_d36a(uint32_t *out, uint32_t *second); /* 0x02bff838 */
void ptp_property_get_d117(uint32_t *out); /* 0x02bff8f0 */
void ptp_property_get_d180(uint32_t *out); /* 0x02bff9b0 */
void ptp_property_get_d1b4(uint32_t *out, uint32_t *second); /* 0x02bffbe4 */
void ptp_property_get_d1b5(uint32_t *out); /* 0x02bffcc8 */
void ptp_property_get_d23f(uint32_t *out); /* 0x02bfff20 */
void ptp_property_get_d244(uint32_t *out); /* 0x02c00084 */
void ptp_property_get_d245(uint32_t *out); /* 0x02c000d4 */
void ptp_property_get_d24f(uint32_t *out); /* 0x02c0011c */
void ptp_property_get_d23e(uint32_t *out); /* 0x02c00164 */
void ptp_property_get_d280(uint32_t *out); /* 0x02c00408 */
void ptp_property_get_d255(uint32_t *out); /* 0x02c006b4 */
void ptp_property_get_d22e(uint32_t *out); /* 0x02c007a4 */
void ptp_property_get_d22f(uint32_t *out); /* 0x02c0080c */
void ptp_property_get_d236(uint32_t *out); /* 0x02c008b0 */
void ptp_property_get_d26f(uint32_t *out); /* 0x02c0093c */
void ptp_property_get_d284(uint32_t *out); /* 0x02c00ba8 */
void ptp_property_get_d285(uint32_t *out); /* 0x02c00bf4 */
void ptp_property_get_d286(uint32_t *out); /* 0x02c00c54 */
void ptp_property_get_d293(uint32_t *out); /* 0x02c00e44 */
void ptp_property_get_d1c6(uint32_t *out); /* 0x02c00f2c */
void ptp_property_get_d1c5(uint32_t *out, uint32_t *second); /* 0x02c01084 */
void ptp_capture_notify(uint32_t reason); /* 0x02c0145c */
void ptp_property_set_notify(uint32_t status); /* 0x02c01748 */
uint32_t ptp_property_set_setting_0628(void); /* 0x02c02c38 */
uint32_t ptp_property_set_setting_05e9(void); /* 0x02c033e4 */
uint32_t ptp_property_set_setting_05f7(void); /* 0x02c03628 */
uint32_t ptp_property_set_settings_0471_047e(void); /* 0x02c05134 */
uint32_t ptp_property_set_setting_07e2(void); /* 0x02c05aa0 */
uint32_t ptp_property_set_setting_072f(void); /* 0x02c05fe8 */
void ptp_property_get_d1b1(uint32_t *out); /* 0x02c08430 */
uint32_t ptp_property_set_setting_063e(void); /* 0x02c096d0 */
uint32_t ptp_property_get_d181(void); /* 0x02c09de4 */
void ptp_capture_status_notify(uint32_t status); /* 0x02c0a0f4 */
void ptp_property_get_d1b3(uint32_t *out); /* 0x02c0a544 */
void ptp_property_get_d296(uint32_t *out); /* 0x02c0a634 */
void ptp_property_get_d2c9(uint32_t *out); /* 0x02c0cc34 */
void ptp_property_get_d235(uint32_t *out, uint32_t *second); /* 0x02c0ee8c */
void ui_update_playback_copy_count(uint32_t action); /* 0x02c10eb0 */
void ui_submit_record_event_gated(int32_t param_1); /* 0x02c116ac */
void ui_command_play_upload_start(void); /* 0x02c1218c */
void ui_error_status_40_sync(void); /* 0x02c1264c */
void ui_start_timer_0142_if_idle(void); /* 0x02c13d6c */
void ui_update_record_recovery_alarm(void); /* 0x02c13e54 */
uint32_t ui_policy_d220_allows_ce14_3_with_d1d4_clear(void); /* 0x02c13ff8 */
void ui_playback_update_candidate(void); /* 0x02c140b8 */
void ui_pre_play_reset_and_mode_request(void); /* 0x02c1412c */
void ui_enqueue_record_event_4_flags(void); /* 0x02c142f8 */
void ui_command_play_ap_irss_end(void); /* 0x02c14580 */
void ui_command_play_ap_multi_disp_black(void); /* 0x02c145f8 */
void ui_command_play_ap_nonwipe(void); /* 0x02c14738 */
void ui_command_play_ap_nonwipe_autoplay(void); /* 0x02c14788 */
void ui_command_play_chg_guide(void); /* 0x02c148c8 */
void ui_command_play_copy_deinit(void); /* 0x02c14968 */
void ui_command_play_copy_start(void); /* 0x02c14a58 */
void ui_command_play_copy_stop(void); /* 0x02c14a80 */
void ui_command_play_date_abort(void); /* 0x02c14ad0 */
void ui_command_play_date_disp(void); /* 0x02c14b20 */
void ui_command_play_date_stop(void); /* 0x02c14b70 */
void ui_command_play_date_deinit(void); /* 0x02c14b98 */
void ui_command_play_deinit(void); /* 0x02c14c88 */
void ui_command_play_delete_abort(void); /* 0x02c14cd8 */
void ui_command_play_delete_display(void); /* 0x02c14df0 */
void ui_command_play_search_create_table_end(void); /* 0x02c14ee0 */
void ui_command_play_search_get_item_num(void); /* 0x02c14f30 */
void ui_command_play_disp_one_current(void); /* 0x02c14fa8 */
void ui_command_play_dpof_set_start(void); /* 0x02c15188 */
void ui_command_play_error_protect(void); /* 0x02c152c8 */
void ui_command_play_error_protect_card(void); /* 0x02c152f0 */
void ui_command_play_highlight_stop(void); /* 0x02c15520 */
void ui_command_play_highlight_stop_menu(void); /* 0x02c15638 */
void ui_command_play_histgram_start(void); /* 0x02c156d8 */
void ui_command_play_info_disp_start(void); /* 0x02c15728 */
void ui_command_play_info_disp_start_next(void); /* 0x02c15750 */
void ui_command_play_init(void); /* 0x02c157a0 */
void ui_command_play_menu_end(void); /* 0x02c157c8 */
void ui_command_play_movie_normal(void); /* 0x02c158e0 */
void ui_command_play_movie_start(void); /* 0x02c15a48 */
void ui_command_play_movie_stop(void); /* 0x02c15a70 */
void ui_command_play_multi_9(void); /* 0x02c15bb0 */
void ui_command_play_multi_disp_osdoff(void); /* 0x02c15bd8 */
void ui_command_play_multi9_start(void); /* 0x02c15c50 */
void ui_command_play_multi_micro_start(void); /* 0x02c15c78 */
void ui_command_play_multi_micro_count_n(void); /* 0x02c15d40 */
void ui_command_play_multi_stop(void); /* 0x02c16374 */
void ui_command_play_osd_change_refresh(void); /* 0x02c163c4 */
void ui_command_play_osd_dpof_ana_end(void); /* 0x02c163ec */
void ui_command_play_osd_refresh(void); /* 0x02c1643c */
void ui_command_play_protect_abort(void); /* 0x02c16464 */
void ui_command_play_send_reserve_one_set(void); /* 0x02c1670c */
void ui_command_play_rotate_abort(void); /* 0x02c168ec */
void ui_command_play_select_abort(void); /* 0x02c16914 */
void ui_command_play_select_current(uint32_t arg0); /* 0x02c16964 */
void ui_command_play_select_last(void); /* 0x02c1698c */
void ui_command_play_select_init(void); /* 0x02c169b4 */
void ui_command_play_selection_before(void); /* 0x02c16a04 */
void ui_command_play_selection_count_n(void); /* 0x02c16a2c */
void ui_command_play_selection_down(void); /* 0x02c16a54 */
void ui_command_play_selection_end(void); /* 0x02c16a7c */
void ui_command_play_selection_next(void); /* 0x02c16aa4 */
void ui_command_play_selection_repeat_before(void); /* 0x02c16acc */
void ui_command_play_selection_repeat_next(void); /* 0x02c16af4 */
void ui_command_play_tp_selection_start(void); /* 0x02c16b1c */
void ui_command_play_tp_selection_end(void); /* 0x02c16b44 */
void ui_command_play_selection_up(void); /* 0x02c16b6c */
void ui_command_play_still_abort(void); /* 0x02c16b94 */
void ui_command_play_voice_start(void); /* 0x02c16dec */
void ui_command_play_zoom_end(void); /* 0x02c16ff4 */
void ui_command_play_zoom_movin_down_with_args(uint32_t arg0); /* 0x02c1701c */
void ui_command_play_zoom_movin_left_with_args(uint32_t arg0); /* 0x02c17044 */
void ui_command_play_zoom_movin_right_with_args(uint32_t arg0); /* 0x02c1706c */
void ui_command_play_zoom_movin_up_with_args(uint32_t arg0); /* 0x02c17094 */
void ui_command_play_zoom_movin_left_up_with_args(uint32_t arg0); /* 0x02c170bc */
void ui_command_play_zoom_movin_left_down_with_args(uint32_t arg0); /* 0x02c170e4 */
void ui_command_play_zoom_movin_right_up_with_args(uint32_t arg0); /* 0x02c1710c */
void ui_command_play_zoom_movin_right_down_with_args(uint32_t arg0); /* 0x02c17134 */
void ui_command_play_zoom_tele_with_args(uint32_t arg0); /* 0x02c17184 */
void ui_command_play_zoom_wide_with_args(uint32_t arg0); /* 0x02c171ac */
void ui_command_play_zoom_face_marking_with_args(uint32_t arg0); /* 0x02c171fc */
void ui_command_play_zoom_face_change_with_args(uint32_t arg0, uint32_t arg1); /* 0x02c17274 */
void ui_command_play_tp_zoom_pinchinout(void); /* 0x02c1729c */
void ui_command_play_tp_zoom_drag(void); /* 0x02c17314 */
void ui_command_play_face_select_with_args(uint32_t arg0, uint32_t arg1); /* 0x02c1733c */
void ui_command_play_face_still_with_args(uint32_t arg0, uint32_t arg1, uint32_t arg2); /* 0x02c17364 */
void ui_playback_star_append_candidate(void); /* 0x02c1738c */
void ui_playback_face_select(void); /* 0x02c17478 */
void ui_playback_face_still(void); /* 0x02c175c4 */
void ui_playback_redeye(int32_t image); /* 0x02c1797c */
void ui_playback_shop_demo_update(int32_t request); /* 0x02c187c8 */
int32_t ui_initialize_playback_settings(void); /* 0x02c18834 */
void ui_command_play_photobook_list_making_with_args(uint32_t arg0); /* 0x02c194f4 */
void ui_command_play_photobook_preview_end(void); /* 0x02c1960c */
void ui_command_play_photobook_select_image_start(void); /* 0x02c19634 */
void ui_command_play_photobook_select_image_end(void); /* 0x02c197c4 */
void ui_command_play_photobook_select_stop(void); /* 0x02c19814 */
void ui_command_play_raw_develop_parameter_set(void); /* 0x02c1afc8 */
void ui_command_play_raw_develop_menu_end(void); /* 0x02c1b1dc */
void ui_command_play_cont_sub_start(void); /* 0x02c1b49c */
void ui_command_play_cont_sub_end(void); /* 0x02c1b4c4 */
void ui_command_play_cont_select_none_deinit(void); /* 0x02c1b514 */
void ui_command_gps_power_search_chg(void); /* 0x02c1b53c */
void ui_command_play_still_anime_end(void); /* 0x02c1b58c */
void ui_command_play_multi_select_end(void); /* 0x02c1b6c8 */
void ui_command_play_multi_micro_tp_select_with_args(uint32_t arg0, uint32_t arg1); /* 0x02c1bd28 */
void playback_dbinit(void); /* 0x02c1c4cc */
void ui_command_play_multi_select_ex_smartphone_osd_refresh(void); /* 0x02c1c5ac */
void ui_command_play_multi_select_ex_ftp_osd_refresh(void); /* 0x02c1c5d4 */
void ui_command_play_multi_select_ex_frameio_osd_refresh(void); /* 0x02c1c5fc */
void ui_command_play_multi_select_ex_heif_osd_refresh(void); /* 0x02c1c624 */
void ui_command_play_dbsearch_count_with_args(uint32_t arg0); /* 0x02c1c6d0 */
void ui_command_play_dbsearch_filter_with_args(uint32_t arg0); /* 0x02c1c6f8 */
void af_mode_table_distribute(void); /* 0x02c1cbfc */
void ui_command_play_multi_select_ex_range_select_touch(void); /* 0x02c1e498 */
void ui_command_play_multi_select_ex_dispchange_one_frame(void); /* 0x02c1e5f0 */
void ui_command_play_multi_select_ex_nonreserved_forcedexit(void); /* 0x02c1e668 */
void ui_command_play_dbsearch_end(void); /* 0x02c1e6e0 */
void ui_command_play_create_reserve_file_abort(void); /* 0x02c1e730 */
void ui_command_play_send_reserve_ftp_one(void); /* 0x02c1e758 */
void ui_command_play_send_reserve_cancel_ftp_one(void); /* 0x02c1e780 */
void ui_command_play_send_reserve_frameio_one(void); /* 0x02c1e7a8 */
void ui_command_play_send_reserve_cancel_frameio_one(void); /* 0x02c1e7d0 */
uint32_t ui_sync_flag_from_setting_0969(void); /* 0x02c1eefc */
void ffpx_movie_path_build(const char *src, char *dst); /* 0x02c1fa34 */
void ui_command_play_wlan_change_mode_start_with_args(uint32_t arg0); /* 0x02c211d0 */
void ui_error_status_clear_5e(void); /* 0x02c21c24 */
void ui_wifi_deinit(void); /* 0x02c21f78 */
void ui_submit_playback_carrier_request(void); /* 0x02c21ff8 */
void ui_wifi_disconnect(void); /* 0x02c22248 */
void ui_change_wireless_record_mode(void); /* 0x02c222c8 */
void ui_wifi_send(void); /* 0x02c22354 */
void ui_wifi_start_viewer(void); /* 0x02c22410 */
void ui_wifi_end_viewer(void); /* 0x02c224e8 */
void ui_wifi_get_gps(void); /* 0x02c225c4 */
void ui_abort_wireless_record_session(void); /* 0x02c22644 */
void ui_wifi_suspend(void); /* 0x02c226b0 */
void ui_wifi_resume(void); /* 0x02c22730 */
void ui_wifi_ap_scan(void); /* 0x02c227b0 */
void ui_wifi_ap_join_candidate(void); /* 0x02c22830 */
void ui_search_wireless_record_peers(void); /* 0x02c229d0 */
void ui_wifi_pc_register_candidate(void); /* 0x02c22a78 */
void ui_start_wireless_wps_request(void); /* 0x02c22b5c */
void ui_wifi_pc_backup_start(void); /* 0x02c22c18 */
void ui_read_wireless_backup_request(void); /* 0x02c22cc8 */
int32_t ui_clear_location_and_wifi_backup_settings(void); /* 0x02c22d3c */
void ui_wifi_delete_backup(void); /* 0x02c25d44 */
void wifi_set_lcd_backlight(void); /* 0x02c25de8 */
void ui_exwifi_init(uint32_t request); /* 0x02c25ef8 */
int32_t ui_wifi_notify_request(uint32_t event, uint32_t value); /* 0x02c26710 */
void ui_power_off_wireless_record_key(void); /* 0x02c267ec */
int32_t ui_initialize_wireless_record_session(void); /* 0x02c2688c */
void ui_initialize_instax_record_session(void); /* 0x02c28588 */
void ui_wifi_instax_deinit(void); /* 0x02c28694 */
int32_t ui_join_instax_record_session(void); /* 0x02c28714 */
void ui_wifi_instax_send(void); /* 0x02c28878 */
void ui_abort_instax_record_session(void); /* 0x02c28950 */
void ui_update_grip_info(void); /* 0x02c2a67c */
int32_t ui_timer_7b_expired(void); /* 0x02c2d5d8 */
uint32_t ui_mode_request(uint32_t event); /* 0x02c2db50 */
void ui_command_update_init(void); /* 0x02c2e7fc */
void ui_command_dps_deinit(void); /* 0x02c2eddc */
void ui_command_update_deinit(void); /* 0x02c2ee04 */
uint32_t ui_policy_code_in_1_to_5fff(void); /* 0x02c2fb8c */
uint32_t ui_mode_in_7000_9fff_or_d000_group(void); /* 0x02c2fc4c */
uint32_t ui_record_event_is_transition_boundary(void); /* 0x02c2fc90 */
uint32_t ui_mode_in_a000_a10e_range(void); /* 0x02c2fcf8 */
uint32_t ui_mode_in_b00c_range(uint32_t mode); /* 0x02c2fd10 */
void ui_acquire_event_reference(uint32_t index, uint32_t group); /* 0x02c2fd78 */
uint32_t ui_allocate_event_token(uint32_t tag); /* 0x02c2ffe8 */
void ui_release_event_reference(uint32_t event_code, uint32_t mode); /* 0x02c305dc */
void ui_release_current_event_reference_at_boundary(void); /* 0x02c30b08 */
uint32_t ui_key_multi_press_check(uint32_t kind); /* 0x02c344b0 */
uint32_t ui_key_repeat_in_progress_check(uint32_t param_1); /* 0x02c34da0 */
void ui_post_event_unless_blocked(uint32_t event, int32_t flag); /* 0x02c35124 */
void ui_submit_record_event(uint32_t event); /* 0x02c35238 */
void ui_sys_beep_request(uint32_t beep_type); /* 0x02c35e30 */
uint32_t ui_update_finder_led(uint32_t event); /* 0x02c36590 */
int32_t ui_avout_dispatch(const uint32_t *request); /* 0x02c370dc */
void ui_command_sys_lcdevf(int32_t param_1); /* 0x02c374f8 */
void ui_command_sys_lcdevf_no_backup_with_args(uint32_t arg0); /* 0x02c3768c */
void ui_command_sys_select_screen(void); /* 0x02c37858 */
void ui_command_sys_bodytube_with_args(uint32_t arg0, uint32_t arg1); /* 0x02c379ac */
void ui_sys_bodytube_with_parameters(uint32_t request, uint32_t value); /* 0x02c37a44 */
void ui_command_sys_avout(uint32_t param_1); /* 0x02c37e60 */
uint32_t ui_select_playback_code(void); /* 0x02c37ee4 */
uint32_t ui_setting_166_or_event_value(void); /* 0x02c37f9c */
int32_t ui_select_hdmi_format_code_from_setting_97a(void); /* 0x02c38024 */
void ui_event_ring_push_current(uint32_t arg0); /* 0x02c382ac */
void ui_enqueue_priority_record_event(uint32_t event, uint32_t command, uint16_t argument); /* 0x02c38ad0 */
void ui_error_status_raise(uint32_t arg0); /* 0x02c3903c */
void ui_sys_lens_power(uint32_t request); /* 0x02c39a88 */
void ui_sys_lens_data(void); /* 0x02c39c50 */
void ui_sys_lens_key(void); /* 0x02c39d20 */
void ui_command_sys_bis_control_with_args(uint32_t arg0); /* 0x02c3a060 */
void ui_trace_machine_event_state(uint32_t machine); /* 0x02c3aa58 */
void ui_dispatch_status_init(uint32_t *period); /* 0x02c3ab30 */
void ui_normalize_and_trace_return_status(int32_t *status); /* 0x02c3ab3c */
uint32_t ptp_prop_code_flag(void); /* 0x02c3aeec */
uint32_t ptp_prop_code_supported(uint32_t code); /* 0x02c3b334 */
void ptp_prop_set_post_view_off(void); /* 0x02c3b600 */
void ui_command_sys_pairing_delete_info(void); /* 0x02c3c080 */
void ui_timer_arm_setting_delay_55(void); /* 0x02c3e1f0 */
void ui_command_sys_bg_transfer_stop(void); /* 0x02c3e284 */
void ui_touch_repeat_direction_events(uint64_t touch_pair, uint64_t touch_pair_hi, void *target_block, const void *source_block); /* 0x02c3ec10 */
void ui_background_image_transfer_control(uint32_t param_1, uint32_t param_2); /* 0x02c40ba8 */
void ui_wb_kelvin_validate(uint32_t value); /* 0x02c41998 */
void ui_timer_restart_6f(uint32_t mode); /* 0x02c43e54 */
void ui_timer_restart_70(uint32_t mode); /* 0x02c43f38 */
void ui_refresh_state_events(void); /* 0x02c4783c */
void ui_peak_hold_level_update(void); /* 0x02c48304 */
void settings_submit_change_default(uint32_t group, uint32_t setting, uint32_t value); /* 0x02c4be6c */
void ui_command_menu_ctrl_with_args(uint32_t arg0, uint32_t arg1); /* 0x02c4bffc */
void ui_menu_operation_command(uint32_t param_1, uint32_t param_2); /* 0x02c4c0b4 */
void ui_command_menu_toggle_change_ctrl(uint32_t arg0, uint32_t arg1); /* 0x02c4cd9c */
void ui_capture_state_store_item(uint32_t id, uint32_t value); /* 0x02c4ea00 */
void ui_post_setting_map_status(void); /* 0x02c535e8 */
void ui_post_report_status(uint32_t arg0); /* 0x02c53a64 */
void ui_start_status_timer(void); /* 0x02c53e0c */
uint32_t ui_menu_group_record_find(uint32_t menu_id_unused, uint32_t setting, uint32_t mode, struct ui_menu_group_record *out); /* 0x02c5b880 */
void ui_menu_notify_group_difference(uint32_t menu_id, uint32_t setting, uint32_t mode); /* 0x02c5b990 */
void ui_menu_post_current_node(void); /* 0x02c5be80 */
void ui_update_selected_menu_snapshot(uint32_t event); /* 0x02c5f7a0 */
void ui_menu_state_save(void); /* 0x02c634b0 */
void ui_menu_state_restore(void); /* 0x02c63508 */
uint32_t ui_menu_grid_preset_steps_forward(void); /* 0x02c643d0 */
void ui_menu_operation_signed_step(uint32_t arg0); /* 0x02c643e4 */
void ui_sys_set_frame_no_mem(void); /* 0x02c65820 */
uint32_t ui_submit_record_event_with_beep(void); /* 0x02c70684 */
void ui_command_seq_standby_chk(void); /* 0x02c77efc */
void ui_command_ftp_reserve_delete_all_with_args(uint32_t arg0); /* 0x02c77f24 */
void ui_menu_update_input_state(uint32_t level, uint32_t menu_id, uint32_t mode, uint32_t setting); /* 0x02c828a4 */
uint32_t ui_menu_pick_row(uint32_t event, uint32_t level, uint32_t menu_id, uint32_t setting); /* 0x02cad5d4 */
uint32_t ui_format_integer_bytes(uint8_t *text, int32_t value, int32_t base, uint32_t width, uint32_t padding); /* 0x02caf580 */
void ui_render_configuration_byte_editor(int32_t initialize); /* 0x02caf754 */
void ui_cycle_debug_editor_cursor(int32_t direction); /* 0x02caf95c */
void ui_request_playback_yc(void); /* 0x02cafac0 */
void scan_format_signed_decimal(char *output, int32_t value); /* 0x02cafb24 */
void ui_draw_custom_white_balance(int32_t initialize); /* 0x02cafb80 */
uint32_t ui_parse_service_hex(const uint8_t *text, uint32_t maximum); /* 0x02cb0050 */
void ui_cycle_debug_editor_digit(int32_t direction); /* 0x02cb00ec */
int32_t ui_handle_custom_white_balance(const struct ui_event_message *msg); /* 0x02cb0228 */
_Bool ui_handle_configuration_byte_editor(const struct ui_event_record *event); /* 0x02cb0bc8 */
void usb_debug_ui_command(const char *param_1, const char *param_2, const char *param_3); /* 0x02cb1780 */
void usb_controller_write_c408(void); /* 0x02cb87bc */
uint32_t usb_bus_speed(void); /* 0x02cb891c */
void usb_set_device_address(uint8_t address); /* 0x02cb8a9c */
void usb_apply_configuration(const uint8_t *config); /* 0x02cb8b20 */
uint32_t usb_device_address(void); /* 0x02cb94d4 */
uint8_t usb_active_configuration(void); /* 0x02cb94f4 */
uint32_t usb_device_state(void); /* 0x02cb9500 */
uint32_t usb_set_configuration_request(int32_t param_1); /* 0x02cbc54c */
int32_t usb_get_descriptor_request(int32_t param_1, uint64_t param_2, uint16_t *param_3); /* 0x02cbc6ac */
void usb_set_mode_byte(uint32_t param_1); /* 0x02cbcf44 */
void usb_device_descriptor_build(int64_t *param_1, uint16_t *param_2, int32_t param_3); /* 0x02cbd07c */
uint32_t usb_config_descriptor_build(int64_t *param_1, uint16_t *param_2, int32_t param_3, int32_t param_4, uint8_t param_5); /* 0x02cbd1c0 */
int32_t usb_string_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed, uint32_t index); /* 0x02cbd700 */
int32_t usb_device_qualifier_build(uint8_t **descriptor, uint16_t *length); /* 0x02cbd7a0 */
int32_t usb_other_speed_config_build(uint8_t **descriptor, uint16_t *length, uint32_t mode, uint32_t speed, uint32_t index); /* 0x02cbd804 */
void usb_bos_descriptor_build(uint8_t **descriptor, uint16_t *length, uint32_t mode); /* 0x02cbd9c0 */
uint64_t diagnostic_response_provider(int64_t *param_1, uint32_t *param_2); /* 0x02cbdcb0 */
uint64_t diagnostic_receive_request(int32_t param_1); /* 0x02cbde24 */
void diagnostic_debug_command(int64_t param_1); /* 0x02cbf00c */
uint32_t diagnostic_dispatch_request(void); /* 0x02cbf738 */
int32_t start_queue_and_task_3e(void); /* 0x02cbf984 */
void usb_commit_class_mode(uint32_t param_1); /* 0x02cc02f8 */
void timer_stop_if_state_2(void); /* 0x02cc0eec */
void usb_class_start_request(uint64_t param_1, uint32_t param_2, uint64_t param_3, uint64_t param_4); /* 0x02cc14e4 */
int32_t scan_send_event4(uint32_t value); /* 0x02cc1a38 */
void scan_submit_path_request(const char *path, void (*callback)(int32_t), void *buffer); /* 0x02cc2600 */
void scan_forward_operation_status(int32_t status, uint32_t first, uint8_t second); /* 0x02cc3554 */
void ptp_publish_device_status(int32_t failed, uint32_t service, uint32_t job_end, uint32_t error_status, uint32_t error_reason, uint32_t disconnect, uint32_t new_job); /* 0x02cc35a0 */
void ptp_publish_job_status(int32_t failed, const char *progress, const char *images_printed); /* 0x02cc35cc */
void ptp_report_start_job(int32_t failed); /* 0x02cc35e8 */
void scan_report_operation1(int32_t status); /* 0x02cc3610 */
void scan_report_operation2(int32_t status); /* 0x02cc3638 */
int usb_debug_command_callback(const char *command); /* 0x02cc5510 */
uint32_t set_type_flag_byte(uint32_t type, uint32_t value); /* 0x02cc6238 */
void scan_encode_and_send_packet(void *packet, uint32_t queued); /* 0x02cc6544 */
uint32_t set_type_flags_gated(uint32_t value); /* 0x02cc6880 */
uint32_t scan_dispatch_protocol_command(void); /* 0x02cc6a90 */
uint32_t scan_queue_operation_8(uint32_t request); /* 0x02cd0594 */
uint32_t scan_submit_index_command(uint32_t flags, uint32_t index); /* 0x02cd0734 */
uint32_t ptp_descriptor_submit_operation(uint16_t code, uint32_t argument, uint64_t context); /* 0x02cd07b4 */
uint32_t scan_next_free_directory(uint32_t first); /* 0x02cd0d30 */
void scan_clear_entry_slots_and_import_counts(uint32_t request); /* 0x02cd0d8c */
void scan_insert_path_index(const char *path, int32_t index); /* 0x02cd1190 */
void scan_submit_path_pair(void); /* 0x02cd15d8 */
void file_scan_initialize_directory(void); /* 0x02cd1620 */
int32_t scan_find_directory(const char *path); /* 0x02cd2114 */
uint32_t file_scan_update_discovery(uint32_t source, const char *name, uint32_t kind); /* 0x02cd41e0 */
uint32_t file_scan_start_discovery_write(const uint8_t *path, uint32_t size); /* 0x02cd4a08 */
int32_t file_scan_get_status(void); /* 0x02cd4b4c */
uint32_t file_scan_validate_drive_path(const uint8_t *request); /* 0x02cd4b58 */
void usb_ptp_patch_object_entries(void); /* 0x02cd4bcc */
void scan_reset_object_formats(uint32_t phase); /* 0x02cd6fd8 */
void scan_initialize_capability_tables(void); /* 0x02cd85b4 */
void ptp_set_property_value(uint16_t code, const uint8_t *input, uint32_t size, void (*completed)(uint32_t result)); /* 0x02cd8620 */
void ptp_codec_reset(int32_t mode); /* 0x02cd92a8 */
uint8_t ptp_transfer_labels_match(const char *path, const char *label); /* 0x02cda7c4 */
void ptp_trace_append_text(const char *text); /* 0x02cda80c */
void ptp_trace_append_hex32(uint32_t value); /* 0x02cda848 */
int32_t ptp_trace_append_decimal3(uint32_t value); /* 0x02cda8bc */
int32_t ptp_print_configure_service(char *output); /* 0x02cda92c */
int32_t ptp_print_get_date_capability(char *output); /* 0x02cdaa50 */
int32_t ptp_print_get_type_capability(char *output); /* 0x02cdaad0 */
int32_t ptp_print_start_job(char *output); /* 0x02cdab50 */
int32_t ptp_print_abort_job(char *output, uint8_t cancel_immediately); /* 0x02cdad58 */
int32_t ptp_print_continue_job(char *output); /* 0x02cdadec */
int32_t ptp_print_get_device_status(char *output); /* 0x02cdae3c */
int32_t ptp_print_get_job_status(char *output); /* 0x02cdae8c */
void ptp_transfer_service(void); /* 0x02cdaef0 */
int32_t ptp_print_notify_job_status(char *output); /* 0x02cdb46c */
int32_t ptp_print_notify_device_status(char *output); /* 0x02cdb4dc */
int32_t ptp_print_file_id(char *output, uint32_t file_id); /* 0x02cdb54c */
int32_t ptp_print_result(char *output, uint32_t result); /* 0x02cdb5ec */
int32_t ptp_trace_parse_hex32(volatile uint32_t *value); /* 0x02cdb6e8 */
int32_t ptp_xml_seek_start_tag(void); /* 0x02cdb878 */
int32_t ptp_xml_seek_end_tag(void); /* 0x02cdbaa4 */
int32_t ptp_xml_skip_declaration(void); /* 0x02cdbcd4 */
int32_t ptp_xml_seek_element(const char *name); /* 0x02cdbdac */
int32_t ptp_xml_seek_element_end(const char *name); /* 0x02cdbf00 */
int32_t ptp_xml_select_element(const char *element); /* 0x02cdc000 */
int32_t ptp_status_read_and_clear_low(const char *element, volatile uint32_t *status); /* 0x02cdc078 */
void ptp_status_read(const char *element, volatile uint32_t *status); /* 0x02cdc0b8 */
void ptp_xml_read_element_text(const char *element, char *output, uint32_t capacity); /* 0x02cdc0ec */
int32_t ptp_read_device_status(void); /* 0x02cdc1bc */
void ptp_read_job_status(void); /* 0x02cdc428 */
void ptp_process_dps_request(void); /* 0x02cdc4a0 */
int32_t ptp_parse_dps_response(void); /* 0x02cdc710 */
void ptp_receive_dps_request(char *packet, uint32_t length); /* 0x02cdcb84 */
void ptp_receive_dps_response(char *packet, uint32_t length); /* 0x02cdcc0c */
uint32_t ptp_dispatch_dps_packet(const char *path, char *packet, uint32_t length); /* 0x02cdcf38 */
int32_t hidsync_create_queue_and_task(void); /* 0x02cdeefc */
void imgdc_calc_recompute(int64_t param_1, uint32_t param_2, int64_t param_3); /* 0x02ce67b8 */
uint8_t imgdc_table_byte_header(uint32_t handle); /* 0x02cec944 */
uint8_t imgdc_table_byte_b(uint32_t handle, uint32_t index); /* 0x02cec964 */
uint8_t imgdc_table_byte_a(uint32_t handle, uint32_t index); /* 0x02cec98c */
uint64_t imgdc_calc_run(uint32_t param_1, int16_t param_2, int16_t param_3, uint32_t *param_4); /* 0x02cecc54 */
uint32_t imgdc_table_key(uint32_t table, uint32_t index); /* 0x02cecf34 */
void imgdc_slot_rates(uint32_t param_1, uint8_t param_2, uint16_t *param_3, uint16_t *param_4, uint16_t *param_5, uint16_t *param_6); /* 0x02cf06f4 */
void imgdc_slot_limits(uint32_t param_1, uint32_t *param_2, uint8_t *param_3, uint8_t *param_4); /* 0x02cf07fc */
_Bool af_profile_id_is_special(int32_t profile_id); /* 0x02cf08e0 */
void recf_cell_pack12_set(uint8_t *cell, int32_t index, uint32_t value); /* 0x02cf1418 */
void af_read_mode_config_record(uint32_t param_1, uint16_t *param_2); /* 0x02cf5818 */
void recf_dfctv_pix_request_fill(const uint8_t *request, uint8_t *result); /* 0x02cf67c8 */
uint16_t processing_film_config_halfword_read(uint32_t index); /* 0x02cf99dc */
uint32_t rtch_sequence_run(uint64_t arg0); /* 0x02cfa2bc */
void rtch_timer_open(uint64_t arg0, uint32_t arg1); /* 0x02d08750 */
uint32_t rtch_channel_stop(void); /* 0x02d0b20c */
uint32_t rtch_channel_start(void); /* 0x02d0b3a4 */
void paf_timer_callback(void); /* 0x02d0d86c */
int32_t paf_reset(void); /* 0x02d0d8a0 */
int32_t paf_register_handler(const uint64_t *handler_pair, int32_t first); /* 0x02d0d9ac */
int32_t paf_shutdown(void); /* 0x02d0daa8 */
void paf_block_clear(void); /* 0x02d0db00 */
int32_t paf_load_block_00(const void *block_bytes); /* 0x02d0db3c */
int32_t paf_load_block_08(const void *block_bytes); /* 0x02d0db78 */
int32_t paf_load_block_88(const void *block_bytes); /* 0x02d0dc68 */
int32_t paf_load_block_98(const void *block_bytes); /* 0x02d0ddc0 */
int32_t paf_load_block_bc(const void *block_bytes); /* 0x02d0e248 */
int32_t paf_load_block_dc(const void *block_a_bytes, const void *block_b_bytes); /* 0x02d0e394 */
int32_t paf_load_block_11c(const void *block_bytes); /* 0x02d0e4e4 */
int32_t paf_load_block_124(const void *block_bytes); /* 0x02d0e5d8 */
void paf_enable(uint32_t on); /* 0x02d0e6b4 */
void paf_enable_done(void); /* 0x02d0e6d8 */
void paf_disable_done(void); /* 0x02d0e75c */
int32_t paf_block_init(void); /* 0x02d0e7bc */
int32_t recf_recif_param_submit_a3(uint8_t *a3, uint8_t *a0, uint16_t arg2, uint16_t arg3); /* 0x02d14278 */
int32_t recf_recif_param_submit_a4(const uint8_t *a4, uint8_t *a0); /* 0x02d1d47c */
void af_stop_hardware_and_close_timer(void); /* 0x02d207f8 */
void image_pipeline_clear_state(void); /* 0x02d27864 */
int32_t imgdc_device_resource_request(uint32_t device, uint64_t flags); /* 0x02d278c8 */
uint32_t imgdc_device_teardown(void); /* 0x02d282d4 */
int32_t imgdc_device_submit(uint32_t device, uint64_t flags, uint8_t *job, uint32_t extra); /* 0x02d282e8 */
int32_t imgdc_device_halt(uint32_t device, uint64_t flags); /* 0x02d28710 */
int32_t imgdc_resource_release(uint32_t device, uint64_t flags); /* 0x02d28adc */
int32_t imgdc_change_submit(uint32_t device, uint32_t unused, uint64_t mask, uint8_t *block); /* 0x02d294ec */
int32_t imgdc_request_submit(uint32_t device, uint32_t mask, const void *config); /* 0x02d29f30 */
int32_t imgdc_submit_prepare(uint32_t device, uint64_t mask, const uint64_t pair[], const void *block); /* 0x02d2a200 */
int32_t imgdc_submit_commit(uint32_t device, uint64_t mask, const void *block); /* 0x02d2a384 */
void processing_register_shadows_build(uint32_t mask, uint8_t *shadows, const void *group_0, const void *group_1, const void *group_2, const void *group_3, const void *group_4, const void *group_5, const void *group_6, const void *group_7, const void *group_8, const void *group_9, const void *group_10, const void *group_11, const void *group_12, const void *group_13, const void *group_14, const void *group_15); /* 0x02d2b018 */
void processing_register_shadows_submit(uint32_t mask, uint8_t *shadows, uint64_t extra); /* 0x02d2b1a4 */
void processing_color_stage_shadows_build(uint32_t mask, void *shadows, void *group_color, void *group_ddc, void *group_468); /* 0x02d2b35c */
void frame_register_write_block(uint32_t param_1, uint8_t param_2, uint32_t param_3); /* 0x02d2f974 */
void frame_register_read_block(uint32_t param_1, uint8_t param_2, uint64_t param_3); /* 0x02d2fca4 */
void frame_register_write_block0(uint32_t index, uint32_t value); /* 0x02d3075c */
void frame_register_read_block0(uint32_t index, uint32_t *value); /* 0x02d3077c */
int32_t playback_send_service_command(uint16_t command, uint32_t size, const uint8_t *packet); /* 0x02d32a8c */
int32_t playback_service_send_0119(uint32_t *param_1); /* 0x02d32bdc */
int32_t playback_service_send_0103(const uint8_t *parameters); /* 0x02d32c64 */
int32_t playback_service_send_0106(const uint8_t *parameters); /* 0x02d32cc8 */
int32_t playback_service_send_0104(const uint8_t *parameters); /* 0x02d32d18 */
int32_t playback_service_send_0129(const uint8_t *parameters); /* 0x02d32e3c */
int32_t playback_service_send_0134(const uint8_t *parameters); /* 0x02d32f14 */
int32_t playback_service_send_0141(const uint8_t *parameters); /* 0x02d32fe0 */
int32_t playback_service_send_0142(const uint8_t *parameters); /* 0x02d3302c */
int32_t ui_api_playback_abort(void); /* 0x02d33158 */
int32_t playback_service_send_0108(const uint8_t *parameters); /* 0x02d3317c */
int32_t playback_service_send_0107(int32_t *param_1); /* 0x02d33200 */
int32_t playback_service_send_0109(const uint8_t *parameters); /* 0x02d332b8 */
int32_t playback_service_send_010b(const uint8_t *parameters); /* 0x02d33300 */
int32_t playback_service_send_010a(const uint8_t *parameters); /* 0x02d33344 */
int32_t playback_service_send_0111(const uint8_t *parameters); /* 0x02d333e4 */
int32_t playback_service_send_010c(const uint8_t *parameters); /* 0x02d33514 */
int32_t playback_service_send_010d(const uint8_t *parameters); /* 0x02d33558 */
int32_t playback_service_send_010f(const uint8_t *parameters); /* 0x02d335e0 */
int32_t playback_service_send_0114(const uint8_t *parameters); /* 0x02d33624 */
int32_t playback_service_send_013e(const uint8_t *parameters); /* 0x02d336b4 */
int32_t playback_service_send_0140(const uint8_t *parameters); /* 0x02d336f8 */
int32_t playback_service_send_0144(uint32_t *parameters); /* 0x02d339e8 */
int32_t playback_service_send_0145(const uint8_t *parameters); /* 0x02d33a2c */
int32_t send_sys_avout_command(const uint32_t *parameters); /* 0x02d33ac8 */
int32_t playback_service_send_011a(const uint8_t *parameters); /* 0x02d33d18 */
void image_service_update_status_bits(uint32_t mask, uint32_t enable); /* 0x02d347e4 */
int32_t avout_send_service_command(uint16_t command, uint32_t size, const void *payload); /* 0x02d350c8 */
int32_t ui_api_system_init(const struct ui_init_block *block); /* 0x02d3590c */
int32_t avout_send_time_request(const uint32_t *parameters); /* 0x02d359cc */
int32_t ui_api_sys_chroma(const int32_t *request); /* 0x02d35df8 */
uint32_t overlay_prepare_count_output(const uint32_t *color); /* 0x02d35ea8 */
int32_t avout_reset_channel(const uint32_t *parameters); /* 0x02d362c0 */
uint32_t ui_receive_event(int32_t *param_1); /* 0x02d36310 */
int32_t avout_release_request(const uint32_t *parameters); /* 0x02d36404 */
int32_t send_playback_avout_command(const uint8_t *parameters); /* 0x02d36428 */
int32_t ui_api_disp_rotate(const volatile uint32_t *rotate); /* 0x02d36470 */
int32_t avout_send_ready(const uint32_t *parameters); /* 0x02d36554 */
int32_t avout_send_parameter_triplet(const uint32_t *parameters); /* 0x02d365f8 */
int32_t avout_send_display_pair(const uint32_t *parameters); /* 0x02d366e8 */
int32_t avout_send_dust_reduction_pair(const uint32_t *parameters); /* 0x02d36718 */
int32_t avout_send_time_triplet(const uint32_t *parameters); /* 0x02d369b4 */
int32_t avout_send_forwarded_command(uint16_t command, uint32_t size, const void *payload); /* 0x02d38794 */
int32_t rec_output_forward_command_600(const uint32_t *words); /* 0x02d387dc */
int rec_output_forward_command_602(const uint32_t *words); /* 0x02d38820 */
int32_t ui_api_update_write(const uint32_t *request); /* 0x02d38848 */
int32_t ui_api_update_deinit(const uint32_t *request); /* 0x02d38884 */
int32_t ui_api_ptp_deinit(const uint32_t *request); /* 0x02d38b14 */
int rec_output_forward_command_508(const int32_t *event); /* 0x02d38b94 */
int rec_output_forward_command_509(const int32_t *event); /* 0x02d38bbc */
int rec_output_forward_command_50a(const int32_t *event); /* 0x02d38be4 */
int32_t ui_api_vendor_init(const uint32_t *request); /* 0x02d38c28 */
int32_t ui_api_vendor_deinit(const uint32_t *request); /* 0x02d38c74 */
int32_t playback_notify_command_803(const void *payload); /* 0x02d39540 */
int32_t playback_post_task2b_command_808(void); /* 0x02d39560 */
int32_t playback_notify_command_804(const void *payload); /* 0x02d39584 */
int32_t playback_notify_command_805(const void *payload); /* 0x02d395a4 */
int32_t playback_notify_command_806(const void *payload); /* 0x02d395c4 */
int32_t playback_notify_command_807(const void *payload); /* 0x02d395e4 */
int32_t playback_notify_command_809(const void *payload); /* 0x02d39664 */
int32_t playback_notify_command_80a(const void *payload); /* 0x02d39684 */
int32_t playback_notify_command_80b(const void *payload); /* 0x02d396a4 */
int32_t playback_notify_command_80c(const void *payload); /* 0x02d396c4 */
int32_t playback_notify_command_80d(const void *payload); /* 0x02d396e4 */
int32_t playback_notify_command_80e(const void *payload); /* 0x02d39704 */
int32_t playback_notify_command_80f(const void *payload); /* 0x02d39724 */
int32_t playback_notify_command_815(const void *payload); /* 0x02d39744 */
int32_t playback_notify_command_810(const void *payload); /* 0x02d39798 */
int32_t playback_notify_command_811(const void *payload); /* 0x02d397b8 */
int32_t playback_notify_command_813(const void *payload); /* 0x02d397d8 */
int32_t playback_notify_command_814(const void *payload); /* 0x02d39888 */
int32_t playback_post_task3a_command_808(void); /* 0x02d398a8 */
int32_t playback_read_settings_wrapper(void *destination); /* 0x02d39d64 */
int32_t playback_delete_settings_wrapper(const int32_t *request); /* 0x02d39d8c */
_Bool check_indexed_path_exists(uint32_t index); /* 0x02d39f08 */
int32_t create_playcont_task(void); /* 0x02d3a084 */
void ui_post_sleep_refresh_event(void); /* 0x02d3a3ac */
void config_mode_toggle(void); /* 0x02d3cc6c */
int32_t playback_receive_event(uint16_t *event, uint16_t *second); /* 0x02d3ccf4 */
int32_t playback_wait_result_event(void); /* 0x02d3cd44 */
int32_t event_flags_2e_set(uint32_t arg0); /* 0x02d3cde0 */
uint32_t rtos_event_wait_forever(uint32_t arg0, uint32_t *flags_out); /* 0x02d3cdfc */
uint32_t service_update_signal_result(uint32_t flags); /* 0x02d3ce14 */
void device_notify_6_then_806(void); /* 0x02d400e8 */
uint64_t diag_cmd_config_reload_bank(uint16_t *param_1); /* 0x02d40290 */
uint64_t diag_cmd_config_save_all(uint16_t *param_1); /* 0x02d40314 */
void service_network_wps_callback(uint16_t result, const struct service_network_wps_result *configuration); /* 0x02d41388 */
void service_network_connection_callback(uint16_t result); /* 0x02d4157c */
int32_t service_network_wps_command(const uint16_t *keys); /* 0x02d41c48 */
int32_t service_network_station_command(const uint16_t *keys); /* 0x02d42118 */
int32_t service_network_read_scan(const uint16_t *keys); /* 0x02d42514 */
uint32_t packed12_entry_get(const uint8_t *table, uint32_t index); /* 0x02d434f4 */
uint64_t adjustment_select_item(uint32_t param_1); /* 0x02d4cad8 */
int32_t adjustment_dispatch_command(const uint16_t *keys); /* 0x02d4d234 */
int32_t usb_diag_blocks_init(void *block_a, void *block_b); /* 0x02d52990 */
uint32_t rtos_event_wait_then_notify(uint32_t mask, uint32_t *flags, uint32_t wait_option); /* 0x02d531e8 */
uint32_t rec_output_publish_status(uint32_t selector); /* 0x02d56dd0 */
void record_aux_request_publish_status_0b(void); /* 0x02d5882c */
uint32_t rec_output_mode_publish_10(void); /* 0x02d59fb0 */
uint32_t record_queue_request_publish_status_11(void); /* 0x02d5a2a8 */
uint32_t rec_output_state_code_set(void); /* 0x02d5a748 */
uint32_t rec_output_publish_status14(void); /* 0x02d5a87c */
uint32_t rec_output_mode_publish_14(void); /* 0x02d5b4e8 */
uint32_t rec_output_mode_publish_15(void); /* 0x02d5b5cc */
uint32_t rec_output_mode_publish_18(void); /* 0x02d5b91c */
uint32_t rec_output_mode_publish_19(void); /* 0x02d5ba80 */
uint32_t rec_output_mode_publish_1d(void); /* 0x02d5bf1c */
uint32_t rec_output_mode_publish_1f(void); /* 0x02d5c268 */
uint32_t rec_output_mode_publish_20(void); /* 0x02d5c30c */
uint32_t rec_output_mode_publish_21(void); /* 0x02d5c3bc */
uint32_t rec_output_mode_publish_22(void); /* 0x02d5c46c */
uint32_t rec_output_mode_publish_23(void); /* 0x02d5c540 */
uint32_t rec_output_mode_publish_24(void); /* 0x02d5c604 */
uint32_t rec_output_mode_publish_25(void); /* 0x02d5c718 */
uint32_t rec_output_mode_publish_26(void); /* 0x02d5c7c8 */
uint32_t rec_output_mode_publish_27(void); /* 0x02d5c86c */
uint32_t rec_output_mode_publish_28(void); /* 0x02d5c93c */
uint32_t rec_output_mode_publish_29(void); /* 0x02d5cb78 */
uint32_t rec_output_mode_publish_2a(void); /* 0x02d5cc48 */
int rec_output_publish_status2b(void); /* 0x02d5ced0 */
int rec_output_publish_status2c(void); /* 0x02d5d030 */
uint32_t rec_output_mode_publish_2f(void); /* 0x02d5d2f4 */
void rec_output_mode_publish_34(void); /* 0x02d5d918 */
int rec_output_publish_status3c(void); /* 0x02d5e490 */
uint32_t rec_output_mode_publish_41(void); /* 0x02d5eb70 */
int rec_output_publish_status4b(void); /* 0x02d5fa70 */
uint32_t rec_output_publish_status4d(void); /* 0x02d60348 */
uint32_t record_queue_request_publish_status_4e(void); /* 0x02d60f04 */
uint32_t rec_output_publish_status4f(void); /* 0x02d611f0 */
uint32_t rec_output_mode_publish_51(void); /* 0x02d61364 */
uint32_t rec_output_mode_publish_59(void); /* 0x02d6192c */
uint32_t rec_output_mode_publish_5e(void); /* 0x02d61c90 */
uint32_t rec_output_mode_publish_60(void); /* 0x02d61de8 */
uint32_t rec_output_mode_publish_6b(void); /* 0x02d62734 */
uint32_t rec_output_mode_publish_6d(void); /* 0x02d62894 */
uint32_t rec_mode_m_lcdgain(void); /* 0x02d63264 */
uint32_t rec_output_report_lcd(void); /* 0x02d634c4 */
uint32_t rec_output_report_flash(void); /* 0x02d63668 */
uint32_t rec_mode_root(void); /* 0x02d64384 */
uint32_t rec_mode_s_root(void); /* 0x02d64714 */
uint32_t rec_mode_s_movie_components(void); /* 0x02d6b14c */
int rec_mode_m_view_single(void); /* 0x02d6baa8 */
int rec_mode_t_charge_flash(void); /* 0x02d6bcf4 */
int rec_mode_t_setparam(void); /* 0x02d6c2dc */
int rec_mode_t_bodytube(void); /* 0x02d6d884 */
uint32_t rec_mode_t_movie(void); /* 0x02d6dedc */
int rec_mode_t_continuous(void); /* 0x02d6f690 */
int rec_mode_t_cwb(void); /* 0x02d746c0 */
int rec_mode_t_single_prev(void); /* 0x02d74e30 */
uint32_t rec_mode_t_s1(void); /* 0x02d76b38 */
int rec_mode_t_deinit(void); /* 0x02d78110 */
int rec_mode_t_init_com(void); /* 0x02d7870c */
int rec_mode_m_sacla_init_com(void); /* 0x02d78bf8 */
int rec_mode_m_sacla_lens(void); /* 0x02d7a9f0 */
int rec_mode_m_sacla_ccd(void); /* 0x02d7ab0c */
int rec_mode_m_sacla_aeaf(void); /* 0x02d7acbc */
uint32_t reset_event_1c_state(void); /* 0x02d7ad7c */
int rec_mode_m_sacla_return_idle(void); /* 0x02d7adec */
int rec_mode_m_sacla_idle(void); /* 0x02d7b0c4 */
int rec_mode_m_sacla_shoot(void); /* 0x02d7b478 */
int rec_mode_m_sacla_change(void); /* 0x02d7c6cc */
int rec_mode_m_sacla_change_display_setting(void); /* 0x02d7c9bc */
int rec_mode_m_sacla_change_shoot_setting(void); /* 0x02d7cf0c */
int rec_mode_m_sacla_framerate(void); /* 0x02d7cf98 */
int rec_mode_m_sacla_lcd(void); /* 0x02d7cfe8 */
int rec_mode_m_sacla_zoom(void); /* 0x02d7d0a4 */
int rec_mode_m_sacla_zoom_opt(void); /* 0x02d7d194 */
int rec_mode_m_sacla_deinit(void); /* 0x02d7d650 */
uint32_t rec_mode_m_sacla_through_setting(void); /* 0x02d7d708 */
int rec_mode_m_sacla_change_continuous(void); /* 0x02d7d874 */
uint32_t rec_mode_m_img_stabi(void); /* 0x02d7da1c */
int32_t rec_mode_m_cf_make_disp_img(void); /* 0x02d7dca0 */
int32_t rec_mode_t_single_prev_view_ready(void); /* 0x02d7de88 */
int memory_event_complete_transition(void); /* 0x02d7ebbc */
int32_t rec_mode_t_single_prev_view_ready_make_image(void); /* 0x02d7f320 */
int32_t rec_mode_m_vg_lib(void); /* 0x02d7f71c */
int32_t rec_mode_m_sacla_histogram(void); /* 0x02d7f9dc */
int32_t rec_mode_t_movie_cut_out(void); /* 0x02d7fbcc */
int32_t rec_mode_m_sacla_mf_dist_info(void); /* 0x02d80608 */
int32_t rec_mode_m_sacla_af(void); /* 0x02d807a0 */
int32_t rec_mode_t_onepush_af(void); /* 0x02d80a68 */
int32_t rec_mode_m_sacla_mf(void); /* 0x02d80e70 */
int32_t rec_mode_t_mf(void); /* 0x02d8103c */
int32_t rec_mode_m_manual_zoom_time(void); /* 0x02d81518 */
int32_t rec_mode_t_manual_zoom(void); /* 0x02d81780 */
int32_t rec_mode_m_sacla_manual_zoom(void); /* 0x02d82730 */
int32_t rec_mode_t_fshutter(void); /* 0x02d8289c */
int32_t rec_mode_m_sacla_fshutter_setting(void); /* 0x02d82a68 */
int32_t rec_mode_m_sacla_checkdepth(void); /* 0x02d82b1c */
void memory_dispatch_finish_present(void); /* 0x02d82c4c */
uint32_t rec_mode_s_still_rec(void); /* 0x02d83180 */
int32_t rec_mode_m_ovf_evf_chg(void); /* 0x02d84798 */
int32_t rec_mode_m_lenscom(void); /* 0x02d84d44 */
int32_t rec_mode_m_sacla_rtmf(void); /* 0x02d84de8 */
int32_t rec_mode_t_rtmf(void); /* 0x02d84ef0 */
int32_t rec_mode_t_dustreduction(void); /* 0x02d85028 */
int32_t rec_mode_m_sacla_dreduction(void); /* 0x02d851b4 */
int32_t rec_mode_t_snapmf(void); /* 0x02d85254 */
int32_t rec_mode_m_sacla_snapmf(void); /* 0x02d85358 */
int32_t rec_mode_t_init_lx(void); /* 0x02d85408 */
int32_t rec_mode_m_sacla_init_lx(void); /* 0x02d8580c */
int32_t rec_mode_t_finder_zoom(void); /* 0x02d8691c */
int32_t rec_mode_m_sacla_finder_zoom(void); /* 0x02d86a18 */
int32_t rec_mode_t_continuous_afchase(void); /* 0x02d86b88 */
int32_t rec_mode_t_single_panorama(void); /* 0x02d891b8 */
void record_memory_mode_enter_refresh(void); /* 0x02d89734 */
int32_t rec_mode_t_preplay_ctrl(void); /* 0x02d89ac4 */
int32_t rec_mode_t_single_multi_exp(void); /* 0x02d89d88 */
int multiple_display_finish_copy(void); /* 0x02d8a36c */
int multiple_display_finish_exposure(void); /* 0x02d8a4cc */
void record_memory_mode_enter(void); /* 0x02d8abec */
int multiple_transition_finish_request(void); /* 0x02d8b01c */
int32_t rec_mode_t_continuous_bracket(void); /* 0x02d8b5b8 */
int32_t rec_mode_m_image_buffer(void); /* 0x02d8e2b0 */
int32_t rec_mode_t_live(void); /* 0x02d8e3c0 */
uint32_t rec_mode_t_ini_lcd(void); /* 0x02d8e8f8 */
uint32_t rec_mode_t_release_s1_lock_keep(void); /* 0x02d8eb28 */
void record_refresh_message_state(void); /* 0x02d8ec70 */
uint32_t rec_mode_m_sacla_release_s1_lock_keep(void); /* 0x02d8ed64 */
uint32_t rec_mode_t_aeaflock(void); /* 0x02d8efdc */
uint32_t rec_mode_m_aflock(void); /* 0x02d8f59c */
uint32_t rec_mode_m_aelock(void); /* 0x02d8f72c */
uint32_t rec_mode_m_sac_aelock(void); /* 0x02d8f8b0 */
uint32_t rec_mode_t_s1_sync(void); /* 0x02d8f9ec */
uint32_t rec_mode_m_sac_synclock(void); /* 0x02d8faec */
uint32_t rec_mode_m_sac_s1_off(void); /* 0x02d8fbb4 */
uint32_t rec_mode_m_sac_afon(void); /* 0x02d8fc74 */
uint32_t rec_mode_t_afon(void); /* 0x02d8fe9c */
uint32_t rec_mode_t_ttl_lock_adjust(void); /* 0x02d90378 */
uint32_t rec_mode_t_afonapi(void); /* 0x02d90638 */
uint32_t rec_mode_t_pcsh(void); /* 0x02d907e0 */
uint32_t rec_mode_m_sacla_pcsh(void); /* 0x02d90b2c */
uint32_t rec_mode_t_movie_af(void); /* 0x02d90cb4 */
uint32_t rec_mode_t_preview(void); /* 0x02d90de0 */
uint32_t rec_mode_m_preview(void); /* 0x02d90eac */
uint32_t rec_mode_t_get_develop_parameter(void); /* 0x02d910cc */
uint32_t record_card_full_224(void); /* 0x02d910ec */
uint32_t rec_mode_t_develop_raw_enter(void); /* 0x02d91150 */
uint32_t rec_mode_t_develop_raw(void); /* 0x02d911cc */
uint32_t rec_mode_t_focus_pos_store(void); /* 0x02d913c8 */
uint32_t rec_mode_m_sacla_focus_pos_store(void); /* 0x02d915f0 */
uint32_t rec_mode_m_awbl(void); /* 0x02d9178c */
uint32_t rec_mode_m_sac_awbl(void); /* 0x02d91928 */
uint32_t rec_mode_t_focus_bkt_pos(void); /* 0x02d91a50 */
uint32_t rec_mode_m_af_frame_clear(void); /* 0x02d91b50 */
uint32_t rec_mode_t_zoom_drive(void); /* 0x02d91e08 */
uint32_t rec_mode_t_onepush_af_sync(void); /* 0x02d92004 */
uint32_t rec_mode_t_onepush_af_uvc(void); /* 0x02d92250 */
uint32_t record_store_20c_or_card_full(void); /* 0x02d92270 */
uint32_t rec_mode_t_levermf(void); /* 0x02d926a8 */
uint32_t rec_mode_m_sacla_levermf(void); /* 0x02d928a0 */
uint32_t rec_mode_t_digital_zoom(void); /* 0x02d92a14 */
uint32_t rec_mode_t_chg_zoom_drive_ena(void); /* 0x02d92b4c */
uint32_t rec_mode_t_movie_caf_chase(void); /* 0x02d92cd4 */
void record_debug_decimal(char *out, int32_t value); /* 0x02d932e8 */
void record_show_aux_text(const struct RecordTextLine *line); /* 0x02d93380 */
void record_show_changed_lens_diagnostics(void); /* 0x02d933a8 */
void record_report_os_error(int32_t error); /* 0x02d93804 */
void reccont_message_send(uint32_t id, uint32_t length, uint64_t payload); /* 0x02d93890 */
int32_t record_publish_notification(uint32_t notification, uint32_t argument); /* 0x02d938e4 */
uint32_t record_repeat_current_notification(void); /* 0x02d939ec */
uint32_t record_value_in_first_six(uint32_t value, uint32_t kind); /* 0x02d94998 */
uint32_t record_report_missing_state(void); /* 0x02d94a34 */
uint32_t record_lookup_value_by_key(uint32_t key); /* 0x02d94ab8 */
void record_sv_enable_count_update(void); /* 0x02d95790 */
void record_store_current_message(void); /* 0x02d9618c */
void record_remove_stored_message_for_capture(uint32_t capture_id); /* 0x02d96614 */
uint32_t reccont_held_message_event_id_get(uint32_t param_1, uint32_t param_2, int32_t param_3); /* 0x02d96810 */
uint8_t *record_stored_message_header(uint32_t message, uint32_t subtype, uint32_t latest); /* 0x02d96b90 */
uint8_t *record_stored_message_payload(uint32_t message, uint32_t subtype, uint32_t latest); /* 0x02d96e90 */
void record_load_stored_message(uint32_t message, uint32_t subtype); /* 0x02d97190 */
void record_remove_oldest_stored_message(uint32_t message, uint32_t subtype); /* 0x02d97308 */
void record_summarize_settings(const void *settings, uint8_t *summary); /* 0x02d98028 */
int32_t char_order_index(uint32_t c); /* 0x02d98794 */
void record_append_decimal_pair(uint32_t value, char *out); /* 0x02d99c3c */
uint16_t record_copy_parameter_label(uint32_t id, char *output); /* 0x02d99cd4 */
int32_t record_find_parameter_task(const char *task); /* 0x02d99d80 */
void record_format_parameter_trace(struct RecordParameterTrace *output, int16_t id); /* 0x02d99dfc */
void record_report_mode_task(const char *task); /* 0x02d99ec0 */
void record_log_changed_task_states(void); /* 0x02d9a190 */
void record_clear_19d0_publish(void); /* 0x02d9b384 */
void record_bump_1bb0_publish(void); /* 0x02d9bbf4 */
uint32_t record_start_command(uint32_t command, void *block); /* 0x02d9cefc */
void record_latch_memory_kind_120e(void); /* 0x02d9d40c */
int record_start_transition(uint32_t operation, const void *requested); /* 0x02d9e1d0 */
uint64_t rec_output_mode_set_and_publish(uint32_t arg0, uint64_t arg1, uint32_t arg2); /* 0x02da4798 */
uint32_t word_03f53ee4_get(void); /* 0x02da4814 */
void diag_focus_report_1206(uint32_t flag); /* 0x02da5bd8 */
void diag_report_pcsh_120a(uint32_t flag, uint32_t value1, uint32_t value2); /* 0x02da5e48 */
uint32_t record_submit_large_request(const struct RecordLargeRequest *request, uint32_t *response); /* 0x02da64b8 */
uint32_t record_query_large_request_twelve(void); /* 0x02da6560 */
uint32_t record_query_aux(const uint32_t *request, uint32_t *output); /* 0x02da76d8 */
void record_sync_1b68_publish(void); /* 0x02da7b64 */
uint32_t record_submit_request_36_37(uint32_t kind); /* 0x02da7c28 */
uint32_t capture_set_event_33_mode(uint32_t mode); /* 0x02da8a78 */
uint32_t record_submit_capture_queue_request(const uint32_t *request, uint8_t *reply); /* 0x02da9a68 */
uint32_t record_message_0x207_status_code(void); /* 0x02da9b10 */
uint32_t record_route_saved_frame_notification(uint32_t notification, uint32_t argument); /* 0x02daa4ec */
void capture_refresh_image_work_addresses(void); /* 0x02dad764 */
uint32_t rec_submit_cmd(uint32_t cmd, uint64_t arg1, uint32_t arg2, uint64_t out_reply); /* 0x02db14dc */
void record_select_current_object(void); /* 0x02dbcd08 */
uint32_t record_memory_capture_category(const void *settings, uint32_t options); /* 0x02dbce84 */
uint32_t record_memory_dispatch_message_206(void); /* 0x02dbcf38 */
uint32_t record_start_single_memory_capture(void); /* 0x02dbcfdc */
uint32_t record_memory_request_message_207(void); /* 0x02dbd1c4 */
uint32_t record_dispatch_present_memory_mode(void); /* 0x02dbd514 */
uint32_t record_analyze_memory_stream_message(void); /* 0x02dbd57c */
void record_update_array(uint32_t index, uint32_t mode); /* 0x02dbd6dc */
void record_set_memory_action_29(void); /* 0x02dbde10 */
void record_refresh_memory_configuration_mode_3(uint32_t id); /* 0x02dbdf30 */
void capture_find_object_in_list0(uint32_t object_id); /* 0x02dbe140 */
uint32_t record_request_memory_window(void); /* 0x02dbe250 */
uint32_t record_memory_frame_mode_gate(void); /* 0x02dbe3d0 */
uint32_t record_route_memory_message(uint32_t notification, uint32_t argument); /* 0x02dbe438 */
uint32_t record_memory_kind_2c_or_flag(void); /* 0x02dbfbb4 */
void record_refresh_object_state(void); /* 0x02dbfcac */
uint32_t record_copy_memory_bytes_to_work(void); /* 0x02dbfde0 */
uint32_t record_copy_memory_words_to_work(void); /* 0x02dbfe70 */
void record_enable_memory_capture_action(void); /* 0x02dbfed0 */
void multiple_exposure_reset_count(void); /* 0x02dc0324 */
void record_operation_step(uint8_t *object, uint32_t mode, uint32_t flag); /* 0x02dc0370 */
void record_memory_event_38_notify(void); /* 0x02dc05d4 */
void record_memory_event_39_notify(void); /* 0x02dc06fc */
void record_report_prev_multi_exposure_error(void); /* 0x02dc0914 */
void set_memory_query_response(uint32_t code); /* 0x02dc0b90 */
void record_import_memory_frame_payloads(void); /* 0x02dc0bf8 */
void record_request_memory_message_window(void); /* 0x02dc10d0 */
uint32_t record_submit_memory_aux_query(const void *input, void *output); /* 0x02dc11e0 */
uint32_t record_query_memory_aux_operation_4(uint32_t *response); /* 0x02dc1288 */
uint32_t record_submit_capture_request(uint32_t kind); /* 0x02dc1e20 */
void record_set_mode_settings(uint32_t mode, const uint32_t *settings); /* 0x02dc2844 */
struct RecordObject *record_compute_capture_conversion(uint32_t operation, uint16_t message, uint32_t value, uint32_t flags, const void *state, const void *settings); /* 0x02dc3e00 */
void record_release_object_list_nodes(struct RecordList *head); /* 0x02dc3ff4 */
uint8_t record_append_object_list(struct RecordList *head, struct RecordObject *object); /* 0x02dc4034 */
uint8_t record_copy_object_list(struct RecordList *destination, struct RecordList *source); /* 0x02dc4088 */
uint32_t record_object_capture_value_matches(const uint32_t *value, struct RecordObject *object); /* 0x02dc43e0 */
struct RecordObject *record_last_object(uint32_t index); /* 0x02dc45c8 */
struct RecordObject *record_allocate_record_object(uint32_t mode); /* 0x02dc45ec */
struct RecordObject *record_find_selected_object(uint32_t group, uint32_t value); /* 0x02dc4758 */
struct RecordObject *record_find_object_kind(uint32_t id, uint32_t group); /* 0x02dc47b0 */
struct RecordObject *record_memory_find_message(uint16_t id, uint32_t group); /* 0x02dc47dc */
uint32_t record_search_selected_group_result(uint32_t value, uint32_t group); /* 0x02dc4820 */
void record_find_object_by_capture_value(uint32_t value, uint32_t list); /* 0x02dc4854 */
struct RecordObject *record_allocate_object_slot(void); /* 0x02dc48b4 */
void record_release_object_slot(struct RecordObject *object); /* 0x02dc4914 */
void record_read_capture_options(uint32_t *mode, uint16_t *source); /* 0x02dc6c0c */
const uint8_t *record_resize_request_record(const uint16_t *request); /* 0x02dc74f8 */
struct RecordObjectGroup *record_object_group(uint32_t index); /* 0x02dc75d8 */
uint32_t record_canonical_object_group(uint32_t group); /* 0x02dc769c */
void record_trace_object_resource(uint32_t phase, const uint32_t *source, const void *request); /* 0x02dc76ec */
void record_group_region_range(uint32_t group, uint32_t region, int16_t *range); /* 0x02dc7e9c */
uint32_t record_group_region_resolve(uint32_t group, uint32_t region); /* 0x02dc7f5c */
int32_t record_group_region_count(uint32_t group, uint32_t region); /* 0x02dc7fc4 */
int32_t record_apply_group_operation(uint32_t group_index, uint32_t argument, uint32_t bytes, uint32_t forward); /* 0x02dc804c */
uint32_t record_object_slot_acquire(uint32_t group, uint32_t param_2, uint32_t argument, uint16_t *out_slot, uint32_t bytes, uint32_t no_wait, uint32_t alternate, uint32_t *out_group); /* 0x02dc8298 */
int32_t record_object_operation_phase(uint32_t group_index, uint32_t argument, uint32_t bytes); /* 0x02dc8650 */
uint32_t record_group_in_mask(uint32_t group); /* 0x02dc886c */
int32_t record_plane_memory_check(uint32_t value, const uint8_t *source, const uint8_t *plane); /* 0x02dc8ab0 */
void record_object_request_close_locked(struct RecordObjectRequest *request); /* 0x02dc8d1c */
void record_object_request_release(struct RecordObjectRequest *request); /* 0x02dc8ec0 */
void record_finish_object_request(struct RecordObjectRequest *request); /* 0x02dc9048 */
uint64_t record_slot_select(uint64_t records, uint32_t index, uint32_t handle); /* 0x02dc9160 */
uint32_t record_open_object_request(struct RecordOpenSource *source, struct RecordObjectRequest *request); /* 0x02dc987c */
uint32_t record_object_requests_probe(uint32_t count, const struct ObjectRequestEntry *entries); /* 0x02dc99d8 */
void record_set_group_set_limits(uint32_t selected, uint32_t second, uint32_t third); /* 0x02dc9c68 */
void record_select_object_group_set(uint32_t selected, uint32_t second, uint32_t third); /* 0x02dc9d74 */
void rec_pending_bits_clear(uint32_t task, uint32_t bit, uint32_t slot); /* 0x02dca0e4 */
uint32_t record_state_close_range(uint32_t slot_index, int16_t first, uint32_t count); /* 0x02dcb358 */
void record_state_reset_all_slots(void); /* 0x02dcb634 */
void record_block_table_init(struct RecordBlockPool *pool, uint16_t *table, uint64_t base, uint64_t size); /* 0x02dcbed4 */
uint64_t record_frame_geometry_build(const struct RecordFrameGeometryRequest *request, uint8_t *out); /* 0x02dccaa0 */
const uint8_t *recf_get_img_area_tbl(uint8_t *ctx, uint32_t index); /* 0x02dccbdc */
void record_set_stage_task_active(int32_t *state); /* 0x02dcd054 */
void record_frame_buffer_layout(uint32_t param_1, struct FrameBufferRecord *record); /* 0x02dcd084 */
void recf_area_record_convert(uint8_t *ctx, uint32_t a, uint32_t b, const uint8_t *src, uint8_t *dst, uint32_t flag); /* 0x02dcd6c8 */
void recf_set_recif(const uint8_t *ctx, uint32_t kind, uint8_t *block); /* 0x02dce1c8 */
void recf_set_recif_fmt(uint8_t *ctx_unused, const uint8_t *src, const uint8_t *rect, uint8_t *out, uint32_t *count); /* 0x02dce5c4 */
void recf_set_recif_dfctv_pix(const uint8_t *ctx, uint8_t *recif); /* 0x02dce76c */
void recf_set_recif_img(uint8_t *ctx, uint32_t kind, const uint8_t *src, const uint8_t *rect, uint8_t *out); /* 0x02dceb54 */
uint32_t recf_block_bind_area(uint8_t *block, uint8_t *area); /* 0x02dceec0 */
void recf_save_state_slot_select(const uint8_t *ctx, uint32_t index, uint32_t *state, uint32_t *slot); /* 0x02dcfc44 */
uint8_t *recf_save_entry_get(uint8_t *ctx, uint32_t slot, uint32_t index, uint32_t mode, uint32_t *entry_id); /* 0x02dcfcc8 */
uint32_t recf_save_entry_trace_write(uint8_t *ctx, uint32_t entry_id, const char *name); /* 0x02dcff08 */
void recf_save_callbacks_select(uint32_t mode, uint32_t entry_id, uint64_t *first, uint64_t *second); /* 0x02dd0114 */
uint32_t recf_save_write_submit(uint8_t *ctx, uint8_t *block); /* 0x02dd019c */
void recf_eoi_marker_check(const uint8_t *data, uint32_t size, uint32_t scan); /* 0x02dd02a8 */
void recf_offset_ccdrw_table_store(const uint8_t *l1, uint8_t *extra, uint32_t mode); /* 0x02dd0418 */
uint32_t recf_save_to_media(uint8_t *ctx, uint32_t index, uint32_t mode, uint8_t *request, uint32_t *status); /* 0x02dd065c */
uint32_t record_state_mode_2d_kind_7_to_9(const void *state); /* 0x02dd0ee8 */
uint32_t record_state_mode_2d_kind_a(const void *state); /* 0x02dd0f7c */
uint32_t record_state_mode_2d_kind_b(const void *state); /* 0x02dd0fa0 */
void recf_calc_recif_param(uint8_t *ctx, uint32_t kind, uint64_t arg2, uint64_t arg3, uint8_t *block, uint32_t flags); /* 0x02dd1bb0 */
uint32_t recf_movie_recc_image_purpose_flags(uint32_t kind, uint32_t flags); /* 0x02dd3330 */
void record_show_channel_text(const char *text); /* 0x02dd4a70 */
int32_t recf_clarity_level(const void *state); /* 0x02dd68f8 */
void recf_clarity_still(const void *state, const void *src_a, const void *src_b, const void *scratch, void *dst); /* 0x02dd6ba4 */
uint32_t recf_rsz_run(uint8_t *ctx, const uint8_t *output, uint8_t *request, uint64_t arg3, uint32_t index, uint32_t option, uint32_t mode, uint32_t *status); /* 0x02ddbec8 */
void record_resize_plane_software(uint8_t *context, const uint8_t *source_plane, uint8_t *destination_plane, const uint8_t *record, uint32_t mode, uint32_t option, uint32_t guard, const void *state); /* 0x02ddc3b0 */
void record_get_mem_area(uint8_t *instance, uint32_t kind, uint8_t *request); /* 0x02ddcd1c */
void recf_calc_params(uint8_t *ctx, uint8_t *source, uint8_t *request, uint8_t *latest, uint8_t *block, uint8_t *area, uint32_t kind, uint32_t flags, uint32_t stack_arg); /* 0x02ddd28c */
uint32_t record_object_request_prepare(uint8_t *context, uint32_t kind, uint32_t size, uint32_t arg3, uint32_t arg4, uint32_t arg5, uint8_t *request); /* 0x02dde9dc */
void record_dump_buffer_to_volume(uint32_t volume, uint32_t kind, uint64_t address, uint32_t size, uint64_t unused, uint64_t name); /* 0x02ddf060 */
uint32_t recf_calc_params_callback_notify(uint8_t *ctx, uint8_t *input, uint32_t kind); /* 0x02de4a54 */
void recf_raid1_param_block_bc_set(const uint8_t *ctx, uint8_t *dst); /* 0x02de4b20 */
void recf_raid1_param_block_258_set(const uint8_t *ctx, uint8_t *dst); /* 0x02de4ea8 */
void recf_raid1_param_block_4e0_set(const uint8_t *ctx, uint8_t *dst); /* 0x02de52a4 */
void recf_raid1_param_block_a0_set(const uint8_t *ctx, uint8_t *dst); /* 0x02de62d8 */
void recf_raid1_param_block_30_set(const uint8_t *ctx, uint32_t kind, uint32_t select, uint8_t *dst); /* 0x02de6340 */
void recf_processing_shadows_prepare(const uint8_t *ctx, uint32_t kind, uint8_t *shadows, uint8_t *block); /* 0x02de64ac */
void recf_iq_frame_offset_pair_get(const uint8_t *ctx, uint32_t kind, int16_t *out_x, int16_t *out_y); /* 0x02de6530 */
void recf_processing_shadows_apply(uint8_t *ctx, uint8_t *block, uint8_t *shadows, uint32_t kind, uint64_t shadows_extra); /* 0x02de69bc */
void recf_iq_rec_info_frame_fields_set(uint8_t *ctx, uint8_t *iq); /* 0x02de6a7c */
void recf_recif_words_648_set(uint8_t *ctx, const uint8_t *record); /* 0x02de7954 */
void recf_recif_halfwords_734_set(uint8_t *ctx, const uint8_t *record); /* 0x02de79ec */
void recf_get_ari_correct_value(uint8_t *ctx, uint8_t *dst); /* 0x02de8064 */
void recf_get_ifp_correct_value(uint8_t *ctx, uint8_t *dst); /* 0x02de8ff4 */
uint32_t recf_processing_kind(void *state, uint32_t mask, uint32_t arg2); /* 0x02ded5d8 */
void processing_params_build_for_frame(const uint8_t *ctx, uint64_t src_a, uint32_t kind, uint32_t flags, uint64_t src_b, uint8_t *out); /* 0x02dee034 */
void recf_raid1_param_block_3be0_set(const uint8_t *ctx, uint8_t *dst); /* 0x02dee7f0 */
void recf_raid1_param_block_570_set(const uint8_t *ctx, uint8_t *dst); /* 0x02dee98c */
void recf_get_correct_raid1_param(const uint8_t *ctx, uint32_t kind, const uint8_t *gate, uint8_t *dst); /* 0x02deebe4 */
uint32_t record_background_transform_plane(uint8_t *state, const struct BackgroundPlane *source, struct BackgroundPlane *destination, uint32_t code); /* 0x02defab0 */
void recf_pr_process_pad_and_run(uint64_t param_1, struct ImageDescriptor *image, struct PlaneLayout *layout); /* 0x02df4684 */
void recf_cell_image_build(uint8_t *context, struct ImageBuffer *image); /* 0x02df7d28 */
uint32_t rng_next_word(void); /* 0x02df8164 */
uint32_t recf_put_to_reg_wr_queue(uint8_t *ctx, uint32_t kind, uint8_t *block); /* 0x02df93a0 */
void record_current_resize_workspace_begin_entry(uint8_t *workspace); /* 0x02df9c2c */
uint32_t record_current_resize_planes(const void *state, void *workspace, const void *source, const void *destination, const void *configuration, uint32_t options); /* 0x02df9f9c */
void record_current_stop_rec_panorama(void); /* 0x02dfd9ec */
void record_current_stop_exposure(uint32_t cause); /* 0x02dfda60 */
uint32_t record_current_stop_continuous_capture(int32_t standby); /* 0x02dfdaf0 */
void record_current_permit_processing(uint32_t value); /* 0x02dfe020 */
int32_t record_sv_get_num_enable_fast(void); /* 0x02dfec90 */
uint32_t reccf_sv_set_develop_parameter(const void *parameter); /* 0x02dff478 */
void reccf_sv_develop_raw(void *callback, uint32_t arg1, uint32_t arg2); /* 0x02dff5dc */
uint32_t record_current_dispatch_primary_event(uint32_t mode); /* 0x02dff7c8 */
uint32_t record_current_dispatch_secondary_event(uint32_t mode); /* 0x02dffb9c */
void record_current_trace_capture_boundary(int32_t index, int32_t boundary); /* 0x02e05224 */
uint32_t record_current_action_processing_kind(uint32_t operation); /* 0x02e05424 */
void record_current_copy_operation_information(uint32_t operation, struct RecordOperationInformation *information); /* 0x02e05530 */
void record_current_update_capture_state_3458c(uint32_t mode, int32_t index); /* 0x02e058f8 */
void record_current_cancel_capture_wait(uint32_t index, uint32_t event); /* 0x02e060a8 */
void record_current_save_resource_profile_blocks(const int16_t *resource_ids); /* 0x02e064e4 */
void record_current_restore_resource_profile_blocks(void *unused_capture, const int16_t *resources); /* 0x02e06658 */
void record_current_trace_offset_kind(uint32_t kind); /* 0x02e06870 */
void record_current_notify_newest_capture(void); /* 0x02e07bac */
int32_t record_current_last_capture_in_sequence(int32_t index); /* 0x02e0904c */
int32_t record_current_count_same_capture_option(int32_t index); /* 0x02e091b0 */
uint32_t record_current_capture_plane_state_is_1_or_2(int32_t index); /* 0x02e09304 */
uint32_t record_background_classify_operation(int32_t context_index); /* 0x02e09330 */
int32_t record_current_capture_by_message_word(uint32_t value); /* 0x02e09d68 */
int32_t record_current_operation_state_count(int32_t index); /* 0x02e09fc8 */
void record_current_mark_related_capture_event(int32_t index, uint32_t event); /* 0x02e0a0c8 */
uint32_t record_current_completed_bit_dd_condition(int32_t index); /* 0x02e0a538 */
uint32_t record_current_submit_plane_request(int32_t index, uint32_t first, uint32_t mode); /* 0x02e0b854 */
void record_current_set_processing_fps_gate(int32_t index, uint32_t request, uint32_t variant, void *record); /* 0x02e0b9f4 */
int32_t record_current_related_processing_reference(uint32_t index); /* 0x02e0ce64 */
void record_current_build_background_service_parameters(uint32_t index, int32_t operation, struct current_service_parameters *parameters, int32_t mode); /* 0x02e0cee4 */
int32_t record_current_previous_unless_selected_capture(uint32_t index); /* 0x02e0d238 */
int32_t record_current_find_capture_by_number(int32_t value, uint32_t number); /* 0x02e0d48c */
void record_current_apply_resource_profile(uint8_t *instance, const int16_t *resources, uint32_t unused, uint32_t one); /* 0x02e0d568 */
void record_current_complete_background_service(struct background_service_request *request, int32_t code, uint32_t status); /* 0x02e0dbc0 */
void record_background_update_plane_geometry(uint32_t context_index, uint32_t code); /* 0x02e0de8c */
void record_background_handle_event(uint32_t context_index, uint32_t code); /* 0x02e0e0d0 */
int32_t record_current_send_background_operation(uint32_t context_index, int32_t operation, int32_t mode); /* 0x02e0e1a0 */
void record_current_clear_disabled_required_flags(uint32_t index); /* 0x02e0eb28 */
void record_current_close_active_display_image_slots(void); /* 0x02e10064 */
void record_current_close_display_streams_for_capture(int32_t capture_index); /* 0x02e100d4 */
void record_current_clear_display_image_memory(void); /* 0x02e10188 */
void record_current_reset_display_image_memory(void); /* 0x02e1028c */
void record_current_release_display_image_slot(int32_t capture, int32_t kind); /* 0x02e10470 */
void record_current_start_display_operation(uint32_t frame_index); /* 0x02e127e4 */
void record_current_close_display_image_streams(void); /* 0x02e13e38 */
void record_current_jpeg_slot_callback_122a(struct jpeg_slot_context *context, uint32_t event, uint32_t slot, uint32_t error); /* 0x02e1566c */
void record_current_jpeg_slot_callback_122b(struct jpeg_slot_context *context, uint32_t event, uint32_t slot, uint32_t error); /* 0x02e159e4 */
void record_current_check_process_shooting_id(const uint8_t *message); /* 0x02e15fc8 */
void record_current_finish_capture(uint32_t index, uint32_t mode); /* 0x02e17458 */
int32_t record_current_capture_index_from_message(void); /* 0x02e17a00 */
int32_t record_current_refresh_capture_index(void); /* 0x02e17f50 */
uint32_t reccf_usb_raw_develop_parameter_locate(uint8_t *frame); /* 0x02e19e64 */
uint32_t reccf_usb_develop_config_texts_absent(void); /* 0x02e19eb4 */
void reccf_usb_raw_get_develop_parameter(void); /* 0x02e19fec */
void record_current_stop_timer_if_armed(void); /* 0x02e1a888 */
void record_current_store_sensor_term_pair(int32_t index); /* 0x02e1a8cc */
uint32_t reccf_usb_raw_develop_frames_prepare(const uint8_t *request); /* 0x02e1aaec */
_Bool record_current_newest_capture_plane_ready(void); /* 0x02e1b0a8 */
_Bool record_current_claim_object_slots(int32_t index); /* 0x02e1b33c */
void record_current_post_trace_task_message(void); /* 0x02e1b594 */
uint32_t record_current_required_operations_absent(int32_t index); /* 0x02e1bcd0 */
int32_t record_current_related_operation_order_ready(uint32_t index, uint32_t operation); /* 0x02e1bd68 */
void record_current_schedule_other_completed_captures(int32_t index, uint32_t event); /* 0x02e1c994 */
int32_t record_current_receive_capture_message(const void *message); /* 0x02e1cb78 */
uint32_t record_current_submit_geometry_plane_requests(uint32_t index); /* 0x02e1d2e8 */
uint32_t record_current_trace_task(void); /* 0x02e1f72c */
const struct RecordOperationPolicy *record_current_find_operation_policy(int32_t operation); /* 0x02e1f89c */
int32_t record_current_initialize_capture_pool(uint32_t pool_kind); /* 0x02e1f8fc */
int32_t record_current_oldest_capture_index(int32_t kind); /* 0x02e1fc68 */
int32_t record_current_capture_count(int32_t kind); /* 0x02e1fcdc */
int32_t record_current_newest_capture_index(int32_t kind); /* 0x02e1fd28 */
uint32_t record_current_fps_gate_ready(void); /* 0x02e1feb8 */
uint32_t record_current_object_entry_available(void); /* 0x02e200c8 */
int32_t record_current_dispatch_command0(void); /* 0x02e205c0 */
void saclac_debug_state_trace(void); /* 0x02e20600 */
void record_current_clone_id_error(int32_t index); /* 0x02e209ac */
struct current_bounds_notification *record_current_bounds_notification(uint32_t code, uint32_t index, uint32_t limit); /* 0x02e20a9c */
uint32_t *record_current_snapshot_dispatch_state(void); /* 0x02e20ddc */
void record_current_frame_id_error(int32_t index); /* 0x02e20fd4 */
int32_t record_current_release_background_context(uint32_t index); /* 0x02e210a4 */
uint32_t record_current_release_resource(uint32_t index); /* 0x02e21128 */
uint8_t *record_current_capture(uint32_t index); /* 0x02e21288 */
void record_current_check_encoded_markers(uint32_t index, uint32_t plane); /* 0x02e21450 */
uint32_t record_current_release_frame(uint32_t index); /* 0x02e217d0 */
uint8_t *record_current_background_context(uint32_t index); /* 0x02e218dc */
void record_current_system_error(int32_t error); /* 0x02e219a8 */
void record_current_report_unknown_error(void); /* 0x02e21b58 */
void record_current_store_configuration(const struct CurrentFrameConfiguration *configuration); /* 0x02e21ba8 */
int32_t record_current_load_configuration(uint32_t mode, uint8_t *output); /* 0x02e21c74 */
int32_t record_current_allocate_frame_from_ring(void); /* 0x02e21ce4 */
int32_t record_current_allocate_frame(void); /* 0x02e21ebc */
int32_t record_current_index_of_capture(uint64_t capture); /* 0x02e21f28 */
struct BackgroundContext *record_current_background_slot(uint32_t index); /* 0x02e21fa4 */
int32_t record_current_capture_at_ordinal(uint32_t ordinal, int32_t kind); /* 0x02e222fc */
int32_t record_current_previous_capture_index(uint32_t index, uint32_t position, int32_t kind); /* 0x02e223a0 */
int32_t record_current_next_capture_index(uint32_t index, uint32_t position, int32_t kind); /* 0x02e224a0 */
int32_t record_current_copy_special_background_task(struct RecordBackgroundTask *task); /* 0x02e227a0 */
uint32_t record_object_claim_request_slot(uint8_t *context, uint32_t slot_tag, uint32_t kind, uint32_t slot_value, uint32_t arg4, uint32_t size, uint32_t *slot_index); /* 0x02e228e8 */
int32_t record_current_copy_dispatch_state(struct RecordDispatchState *state); /* 0x02e22e3c */
int32_t record_current_set_dispatch_state(const struct current_frame_dispatch_state *state); /* 0x02e22e78 */
void *record_current_background_task(int32_t task); /* 0x02e22f5c */
int32_t record_current_dispatch_primary_transition(uint32_t channel, uint32_t input); /* 0x02e231e4 */
uint32_t record_current_set_index_and_update(uint32_t index, uint32_t value); /* 0x02e2348c */
void record_current_mark_class_required_operations(uint32_t index); /* 0x02e24f18 */
void record_current_mark_required_after_completion(uint32_t index); /* 0x02e250cc */
void record_current_mark_required_by_mode(uint32_t index); /* 0x02e25810 */
void record_current_update_capture_operation_flags(uint32_t index); /* 0x02e27508 */
void record_current_update_operation_transition(void); /* 0x02e28564 */
void record_current_build_resource_plane(int32_t index); /* 0x02e29d04 */
void record_current_load_resource_settings(int32_t index); /* 0x02e2ba88 */
void record_current_mark_capture_completion(uint32_t index); /* 0x02e2bbe8 */
void record_current_complete_capture_profile(uint32_t index); /* 0x02e2c7b4 */
uint32_t record_current_mark_operation_77(int32_t index); /* 0x02e2db1c */
void record_background_publish_resource_block(int32_t context_index); /* 0x02e31cb0 */
uint32_t record_background_render_plane_pair(struct BackgroundTracker *tracker); /* 0x02e337cc */
void record_background_initialize_tracker(struct BackgroundTracker *tracker); /* 0x02e33dac */
void record_background_extract_counts(const struct BackgroundTracker *tracker, uint8_t *out); /* 0x02e33e60 */
void record_background_select_aspect_dimension(uint32_t kind, uint32_t aspect, int32_t *dimension); /* 0x02e34490 */
uint32_t record_background_render_scaled_plane(struct BackgroundTracker *tracker); /* 0x02e34558 */
void record_background_render_tracker(struct BackgroundTracker *tracker); /* 0x02e34fc8 */
void record_background_compute_parameters(struct BackgroundTracker *tracker, uint8_t *counts, uint64_t *metadata, void *profile); /* 0x02e35210 */
const uint8_t *record_background_find_operation_descriptor(uint32_t operation, uint32_t kind); /* 0x02e3548c */
void record_background_unknown_error(void); /* 0x02e35514 */
int32_t record_background_queue_service_message(const struct ServiceBlock *block); /* 0x02e35698 */
void record_background_send_panorama_create(uint64_t token, const struct BackgroundIds *ids, uint64_t argument); /* 0x02e35920 */
int32_t record_background_create_capture_task(uint32_t queue_id, const char *name, uint32_t priority); /* 0x02e35cd4 */
void record_background_initialize_context(struct BackgroundContext *context); /* 0x02e35d50 */
void record_background_set_context_state(struct BackgroundContext *context, uint8_t *state); /* 0x02e35dc4 */
void record_background_copy_parameters(struct BackgroundContext *context, const struct BackgroundParameters *parameters); /* 0x02e35e88 */
int record_background_open_object(struct BackgroundContext *context, uint32_t object, uint32_t extra, uint32_t a, uint32_t b); /* 0x02e362dc */
void record_background_close_object(struct BackgroundContext *context, uint32_t object, uint32_t extra); /* 0x02e36540 */
void record_background_set_operation_objects(struct BackgroundContext *context, uint32_t operation, uint32_t mode); /* 0x02e366c8 */
void record_background_apply_operation_object_rule(struct BackgroundContext *context, uint32_t operation, uint32_t open); /* 0x02e366f8 */
void record_background_dispatch_operation_objects(struct BackgroundContext *context, uint32_t operation, uint32_t mode); /* 0x02e368e4 */
const struct BackgroundPlane *record_background_get_object_plane(struct BackgroundContext *context, uint32_t object, uint32_t extra); /* 0x02e36938 */
void record_background_invoke_callback(struct BackgroundContext *context, uint32_t code, uint32_t argument); /* 0x02e36974 */
uint32_t record_background_context_operation(const struct background_context *context); /* 0x02e36a20 */
void record_background_cancel_wait(struct BackgroundContext *context, uint32_t wait); /* 0x02e36a4c */
void record_background_cancel_all_waits(struct BackgroundContext *context); /* 0x02e36be8 */
void record_background_set_context_operation(struct background_context *context, uint32_t operation); /* 0x02e36cb8 */
int32_t record_background_transition_request_supported(const struct BackgroundContext *context, uint32_t request); /* 0x02e36d20 */
uint32_t record_background_simple_request_result(const struct BackgroundContext *context, uint32_t request); /* 0x02e36db4 */
void record_background_apply_operation_followup(struct BackgroundContext *context); /* 0x02e36e04 */
uint32_t record_background_apply_operation_transition(struct BackgroundContext *context, uint32_t operation); /* 0x02e36eb8 */
uint32_t rec_finish_stage_operation(struct BackgroundContext *context, const struct StageFinishParameters *parameters); /* 0x02e3707c */
uint32_t record_background_finish_stage_delayed(struct BackgroundContext *context, const struct StageFinishParameters *parameters); /* 0x02e37eec */
uint32_t record_background_stage_plane_transform(struct BackgroundContext *context, uint32_t stage); /* 0x02e3cd80 */
void rec_log_background_stage_event(const struct BackgroundContext *context, uint32_t event); /* 0x02e40eb4 */
uint32_t rec_process_stage_96(struct BackgroundContext *context, uint32_t selector); /* 0x02e412d4 */
void rec_draw_capture_frame_counters(const struct BackgroundContext *context, const struct BackgroundPlane *frame); /* 0x02e42c6c */
void rec_run_background_stage_sequence(struct BackgroundContext *context); /* 0x02e49a60 */
void rec_run_background_capture_queue(uint32_t queue); /* 0x02e4aa04 */
void develop_shadow_tone_offset(uint8_t *state, uint8_t *out); /* 0x02e4b85c */
void develop_black_tone_byte(uint8_t *state, uint8_t *out); /* 0x02e4bafc */
void capture_write_quality_label(const uint8_t *state, char *metadata); /* 0x02e4ca94 */
int32_t rec_combine_orientation_codes(uint32_t first, uint32_t second); /* 0x02e51c74 */
void background_frame_callback_error(const char *file, uint32_t line, const char *message, uint64_t flags); /* 0x02e51d38 */
int32_t record_current_format_number(uint8_t *output, struct number_format_value value, uint32_t digits, uint32_t padding); /* 0x02e51e20 */
void frame_assert_log(const char *message, uint32_t count, const uint32_t *args); /* 0x02e51e78 */
void rec_trace_operation(uint32_t operation); /* 0x02e52560 */
void rec_trace_operation_begin(uint32_t operation); /* 0x02e52574 */
void record_change_memory_protect_type(uint32_t mode, uint64_t address, uint64_t size); /* 0x02e52740 */
void rec_operation_bitmap_clear_all(uint32_t *bits, uint32_t count); /* 0x02e52794 */
void rec_operation_bitmap_clear(uint32_t *bits, uint32_t bit); /* 0x02e527c8 */
void rec_operation_bitmap_union(uint32_t *destination, const uint32_t *source, uint32_t bits); /* 0x02e52884 */
void rec_operation_bitmap_set(uint32_t *bits, uint32_t bit); /* 0x02e528d0 */
uint32_t rec_operation_bitmap_test(const uint32_t *bitmap, uint32_t operation); /* 0x02e52944 */
void rec_operation_bitmap_union_listed(uint32_t *destination, const uint32_t *source, const uint32_t *list); /* 0x02e52ae0 */
void memory_fill_u64_pattern(uint8_t *dst, uint64_t pattern, uint32_t size); /* 0x02e52e1c */
void recf_heif_end_check(const uint8_t *data, uint32_t size, uint32_t marker, uint32_t scan); /* 0x02e52ec8 */
void rec_set_work_pool(void *work_pool); /* 0x02e543b8 */
void *rec_get_resource_slot_7(const int16_t *resource_ids); /* 0x02e54d4c */
void *rec_get_resource_slot_8(const int16_t *resource_ids); /* 0x02e54e70 */
void *rec_get_resource_slot_9(const int16_t *resource_ids); /* 0x02e54f94 */
void *rec_work_pool_entry(const void *resources); /* 0x02e550b8 */
void rec_reset_processing_workspace(void *workspace); /* 0x02e575c8 */
void rec_build_crop_geometry(const struct CropFrame *source, struct CropRequest *request, const struct CropRectEntry *rects, struct CropGeometry *result, struct CropFrame *output); /* 0x02e57650 */
uint32_t reccf_raw_develop_record_parse(uint8_t *frame, const uint8_t *source, uint64_t *located); /* 0x02e5be60 */
void recf_context_from_request(uint8_t *ctx, uint8_t *request, uint8_t *record); /* 0x02e5c210 */
void reccf_get_develop_para_wb_shift(int32_t value, int32_t *out); /* 0x02e5e224 */
void reccf_set_develop_para_wb_shift(int32_t value, uint8_t *field); /* 0x02e5e330 */
void reccf_set_develop_para(const uint8_t *context, const uint8_t *source, uint8_t *out); /* 0x02e5e494 */
void reccf_get_develop_para(const uint8_t *block, uint32_t present, int32_t *out); /* 0x02e5f99c */
void develop_append_highlight_label(char *destination, uint64_t unused_arg1, uint8_t *state); /* 0x02e61974 */
uint32_t keyed_value_lookup(uint32_t index); /* 0x02e641c8 */
void recmv_movie_type_update(void); /* 0x02e64830 */
void recmvr_cb_compress_report(uint32_t unused_arg0, uint8_t *context, uint32_t arg2, uint32_t arg3); /* 0x02e66478 */
int32_t recmvr_get_file_index(uint64_t key, uint32_t *out); /* 0x02e66964 */
void recmvr_select_create_img_route_calls(uint32_t mode, void (**first_handler)(void), void (**second_handler)(void)); /* 0x02e66e58 */
void recmvr_shift_file_info(void); /* 0x02e6751c */
void recmvr_start_one_second_timer(void); /* 0x02e6813c */
int32_t recmvr_store_request_and_dispatch(uint32_t unused_arg0, uint8_t *context, const struct RequestBlock48 *request, uint32_t mode, uint32_t option); /* 0x02e68658 */
void recmvr_end_compress_timeout(void); /* 0x02e68ab0 */
void record_plane_dispatch(uint8_t *context); /* 0x02e6b1fc */
void record_plane_dispatch_with_rec_field(uint8_t *context, const uint8_t *rec); /* 0x02e6b248 */
void recmvr_frame_event_update(uint8_t *context, uint32_t bits); /* 0x02e6b360 */
void recmvr_dispatch_request(void); /* 0x02e6c4cc */
int32_t record_submit_command_1291(void); /* 0x02e6eba8 */
void recmva_make_send_data(uint8_t *context, uint32_t count); /* 0x02e6ebf4 */
void record_send_command_1291(void); /* 0x02e6f348 */
void recmb_send_sv_ppfp(uint64_t arg0, const uint64_t *value); /* 0x02e6f5b4 */
int32_t record_encoder_buffer_index_from_state(const uint8_t *context, uint32_t state); /* 0x02e77704 */
int32_t record_encoder_buffer_index_state0(int64_t arg0); /* 0x02e7779c */
void movie_init_edit_atom(uint8_t *atom); /* 0x02e77adc */
void movie_init_handler_atom(uint8_t *atom, const void *handler); /* 0x02e77bcc */
void movie_init_data_reference_atom(void *unused_context, uint8_t *atom); /* 0x02e77c54 */
uint32_t lookup_triple_key_value(uint32_t key0, uint32_t key1, uint32_t key2); /* 0x02e7ab24 */
void volume_rows_init(uint64_t rows); /* 0x02e811d0 */
uint32_t dispatch_key_table_entry(uint32_t key); /* 0x02e81934 */
int32_t dispatch_state_word_flag(void); /* 0x02e82794 */
int32_t record_mode_apply_and_report(void); /* 0x02e841b8 */
int32_t create_syscont_task(void); /* 0x02e851c0 */
void syscont_send_identification_notification(void); /* 0x02e8534c */
void syscont_notify_impossible_cell(void); /* 0x02e8707c */
void usb_store_block_if_changed(const uint8_t *block); /* 0x02e880e8 */
void usb_store_word_58cc_if_changed(uint32_t value, uint32_t flag); /* 0x02e881a0 */
void usb_store_word_5a44_if_changed(uint32_t value); /* 0x02e88228 */
uint32_t register_latched_handler_once(void); /* 0x02e8a8d0 */
uint32_t usb_fsm_step(uint64_t param_1); /* 0x02e8ba58 */
uint32_t usb_fsm0_event_handler(void); /* 0x02e8c204 */
void dcfu_usb_control_task(void); /* 0x02e8cf48 */
uint32_t usb_diag_class_init(void); /* 0x02e8d004 */
int32_t usb_class2_init(void); /* 0x02e8d4bc */
uint64_t usb_class4_init(void); /* 0x02e8d8e0 */
void dcfu_report_usb_status(int32_t status); /* 0x02e8edcc */
int32_t usb_diag_descriptors_load(void); /* 0x02e8eea4 */
int32_t usb_post_message_9409(uint32_t first, uint32_t second); /* 0x02e8f380 */
uint64_t usb_vbus_change_handler(void); /* 0x02e8fa80 */
int32_t usb_post_message(uint8_t tag, uint16_t id, uint32_t length, const void *payload); /* 0x02e8fe94 */
int32_t dcfu_initialize_usb_control_task(void); /* 0x02e8fec8 */
int32_t usb_post_connect_message(uint64_t tag, uint64_t payload); /* 0x02e8ff98 */
void dcfu_notify_system_mujin(uint32_t status); /* 0x02e9091c */
void dcfu_send_execution_message(uint32_t source, uint32_t destination, uint32_t event); /* 0x02e90998 */
void dcfu_dispatch_debug_key_event(uint32_t arg0, uint32_t arg1); /* 0x02e909e8 */
void dcfu_save_execution_message(uint32_t payload_bytes); /* 0x02e90a10 */
void execution_post_action_event(void); /* 0x02e90aa8 */
void execution_consume_pending_control_value(void); /* 0x02e90ba0 */
int32_t dcfu_lookup_execution_value(const char *name, const struct dcfu_execution_value_entry *table); /* 0x02e90c90 */
int32_t usb_debug_event_name_callback(const char *key, const char *state); /* 0x02e90d00 */
int32_t dcfu_lookup_execution_name(const char *name); /* 0x02e916a8 */
int32_t parse_decimal_digits(uint8_t *param_1, uint32_t param_2); /* 0x02e91a44 */
uint64_t parse_hex_digits(uint8_t *param_1, uint32_t param_2); /* 0x02e91ab0 */
uint32_t dcfu_query_execution_argument(uint32_t action, uint32_t argument); /* 0x02e91df8 */
void dcfu_display_execution_arguments(void); /* 0x02e922a4 */
void dcfu_execute_device_notification_action(void); /* 0x02e9265c */
int32_t dcfu_initialize_execution_task(void); /* 0x02e9295c */
void dcfu_execution_task_entry(void); /* 0x02e92b6c */
int log_enabled(void); /* 0x02e92b7c */
void imaging_report_pending_error(void); /* 0x02e949cc */
int32_t playback_initialize_image_metadata(uint8_t *context, const uint8_t *source); /* 0x02e957ac */
void imslib_task_main(void); /* 0x02e993ec */
int32_t dcfu_initialize_pending_transfer_task(void); /* 0x02e9bbec */
int32_t playback_format_exif_datetime(const void *datetime, char *text); /* 0x02e9ca90 */
int32_t timezone_format_offset(char *out); /* 0x02e9cb50 */
uint32_t dcfu_query_operation_log_enabled(uint32_t operation); /* 0x02e9cf50 */
void dcfu_write_exception_log(uint32_t operation, uint32_t detail); /* 0x02e9cfdc */
void dcfu_write_log_region(int32_t mode, const void *data, uint32_t offset, uint32_t bytes); /* 0x02e9d1b0 */
void dcfu_write_hangup_log(uint32_t operation, int32_t mode); /* 0x02e9d22c */
uint64_t diagnostic_console_result_adapter(uint64_t *param_1); /* 0x02e9d7a8 */
void console_lock(void); /* 0x02e9d7f8 */
void console_unlock(void); /* 0x02e9d81c */
void console_line_scan(void); /* 0x02e9d870 */
void dcfu_write_console_text(const char *text); /* 0x02e9dc88 */
int32_t console_command_not_found(int32_t argument_count, const char *const *arguments); /* 0x02e9dd00 */
int32_t console_command_parse_error(void); /* 0x02e9dd3c */
int32_t console_command_hello(void); /* 0x02e9e704 */
uint32_t console_command_setname(void); /* 0x02e9e724 */
int32_t console_command_key(int32_t argument_count, const char *const *arguments); /* 0x02e9e7c0 */
void aiproc_memory_map_check(uint64_t region_base, uint32_t region_size, uint64_t buffer, uint32_t buffer_size); /* 0x02e9f4d0 */
void aiproc_set_busy(uint32_t value); /* 0x02e9f560 */
uint64_t aiproc_status_hook(void); /* 0x02e9f56c */
uint32_t aiproc_transfer_done(void); /* 0x02e9fc5c */
uint32_t aiproc_wait_done(uint32_t arg0); /* 0x02e9fca0 */
void aiproc_fatal(uint64_t param_1, uint32_t param_2); /* 0x02e9fcf4 */
void set_sequence_trace_fields(uint16_t first, uint16_t second, uint16_t third); /* 0x02ea12c8 */
void report_sequence_trace(void); /* 0x02ea12ec */
int32_t create_sequence_dispatch_task(void); /* 0x02ea19bc */
void record_playback_event_slot(uint16_t slot, uint16_t kind); /* 0x02ea8d98 */
uint32_t next_playback_event_token(uint32_t token); /* 0x02ea8f48 */
int32_t send_playback_event(uint32_t event, uint32_t argument); /* 0x02ea9bbc */
void submit_playback_device_selection_cache(void); /* 0x02eaabdc */
int32_t linux_load_task(void); /* 0x02eb22e8 */
int32_t post_queue_98_message(uint32_t value, const void *source); /* 0x02eb3c48 */
void cache_operation1_size32(uint64_t address, uint32_t size); /* 0x02ed7ad8 */
void cache_operation2_size32(uint64_t address, uint32_t size); /* 0x02ed7af0 */
int32_t channel_driver_init(void); /* 0x02ee944c */
int32_t chunked_channel_transfer(uint32_t mode, uint32_t index, uint8_t *buf, uint32_t len, uint32_t timeout); /* 0x02eecb30 */
void processing_packed_groups_to_shadows(const uint8_t *block, uint8_t *shadows); /* 0x02f17e54 */
void processing_shadows_submit_entry(const uint32_t *word_ptr, uint64_t arg1, uint64_t arg2); /* 0x02f17ee0 */
void processing_stage_flags_expand(const uint8_t *bytes, uint32_t *words); /* 0x02f18a88 */
void scan_copy_stream_tag_and_configuration_blocks(const uint8_t *context, uint8_t *destination); /* 0x02f19804 */
uint32_t processing_stage_flag_x22_test(const void *input); /* 0x02f1a5b4 */
uint32_t processing_group828_gain_ratio(uint32_t a0, uint32_t a1, uint32_t scale, uint32_t num, uint32_t limit, uint32_t den); /* 0x02f1acc0 */
void processing_selector_halfwords_expand(uint8_t selector, uint16_t *out); /* 0x02f1af74 */
void processing_record_selector_expand(uint32_t value, uint8_t *bytes, uint16_t *halves); /* 0x02f1b414 */
uint8_t processing_gain_product_byte(uint8_t a0, uint8_t a1, uint8_t a2, uint8_t a3, uint8_t a4, uint8_t a5, uint8_t a6, uint8_t a7, uint8_t s0, uint8_t s1, uint8_t s2); /* 0x02f1b644 */
void processing_config_row_10_read(uint32_t value, uint8_t *out); /* 0x02f1bcf4 */
void processing_stage_row_bytes_halfwords_read(uint32_t index, uint8_t *bytes, uint16_t *halves); /* 0x02f1c270 */
uint32_t processing_stage_flag_xa_test(const uint8_t *input); /* 0x02f1c698 */
void processing_group_30a_table_pair_read(uint16_t *out_a, uint16_t *out_b, uint8_t x, uint8_t y); /* 0x02f1cbc4 */
void processing_halfword_index_by_film(uint32_t color_flag, uint32_t selector, uint32_t film, uint16_t *out); /* 0x02f1d698 */
void processing_halfwords_row_by_index(uint32_t index, uint16_t *out); /* 0x02f1d82c */
void processing_halfwords_9_expand(uint32_t value, uint16_t *out); /* 0x02f1da04 */
void processing_halfwords_by_kind(const void *inputs, uint32_t kind, uint16_t *out); /* 0x02f1db9c */
void processing_input_2b4_class(uint32_t value, uint32_t *out); /* 0x02f1e2cc */
void processing_stage_4_row_byte_read(uint32_t value, uint32_t selector, uint8_t *out); /* 0x02f1ef0c */
void processing_stage_4_config_keys_row_copy(uint32_t index, uint32_t *out); /* 0x02f1ef90 */
uint32_t processing_stage_4_config_byte_read(uint32_t a, uint32_t b, uint32_t c, uint32_t d); /* 0x02f1f0d4 */
uint8_t processing_stage_4_row_byte(uint32_t a, uint32_t b, uint32_t c, uint32_t d); /* 0x02f1f16c */
void processing_chroma_coefficients(int64_t *out, uint8_t row); /* 0x02f20430 */
void color_matrix_build_and_pack(uint64_t arg0, uint64_t arg1); /* 0x02f22b38 */
void processing_tone_build_and_pack(const void *ctx, void *dst); /* 0x02f22f90 */
uint8_t processing_selective_color_kind_reala(const uint8_t *input); /* 0x02f260fc */
uint8_t processing_selective_color_kind_ordinary(const uint8_t *input); /* 0x02f26170 */
void processing_selective_color_header_build(const void *input, uint8_t *out); /* 0x02f261d4 */
void processing_selective_color_rows_reala(const void *input, uint8_t *out); /* 0x02f26400 */
void processing_selective_color_rows_ordinary(const void *input, uint8_t *out); /* 0x02f265b4 */
void selective_color_rows_dispatch(uint64_t arg0, uint64_t arg1); /* 0x02f267fc */
void processing_selective_color_boundaries_reala(const void *input, uint8_t *out); /* 0x02f26824 */
void processing_selective_color_boundaries_ordinary(const void *input, uint8_t *out); /* 0x02f268b4 */
void selective_color_boundaries_dispatch(uint64_t arg0, uint64_t arg1); /* 0x02f26978 */
void processing_selective_color_parameters_build(const void *input, uint8_t *out); /* 0x02f26b40 */
void processing_tone_points_copy_to_three_curves(const uint16_t *points, uint8_t *group); /* 0x02f26d3c */
uint8_t processing_tone_selector_remap(uint8_t selector, uint8_t channel); /* 0x02f26d6c */
void processing_tone_curves_copy(const uint8_t *ids, uint8_t *exponents, uint8_t *points); /* 0x02f26dc8 */
void processing_tone_selectors_298_1(const uint8_t *inputs, uint8_t *selectors); /* 0x02f2796c */
void processing_tone_selectors_298_2(const uint8_t *inputs, uint8_t *selectors); /* 0x02f279e8 */
void processing_tone_selectors_298_3(const uint8_t *inputs, uint8_t *selectors); /* 0x02f27a64 */
void processing_tone_selectors_by_kind_flag(uint32_t kind, uint32_t flag, uint8_t *selectors); /* 0x02f27ae0 */
void processing_tone_selectors_by_kind_look(uint32_t kind, uint32_t look, uint8_t *selectors); /* 0x02f27b30 */
uint32_t processing_stage_flag_x7_config_b5_off(void); /* 0x02f27c90 */
uint32_t processing_stage_flag_x9_config_mask(const uint8_t *input); /* 0x02f27cb0 */
void processing_tone_selectors_config_1f145_read(uint32_t value, uint8_t *selectors); /* 0x02f27e50 */
void processing_tone_curves_config_1f146(uint8_t *group); /* 0x02f27fc0 */
void processing_tone_curves_config_1f147(uint8_t *group); /* 0x02f28004 */
void processing_tone_parameters_no_color_build(uint8_t a, uint8_t b, uint8_t *group); /* 0x02f28048 */
void processing_tone_parameters_config_1f145_build(uint8_t *inputs, uint8_t a, uint8_t b, uint8_t *group); /* 0x02f280f8 */
void processing_tone_normal_parameters_build(uint8_t *ctx, uint32_t arg1, uint8_t kind, uint8_t *out); /* 0x02f28154 */
void processing_tone_parameters_dispatch(const uint8_t *inputs, uint8_t *group); /* 0x02f281ac */
void processing_group630_records_scale(const uint8_t *selectors, const uint8_t *scales, uint8_t *record); /* 0x02f2c394 */
void processing_group630_records_store(const uint8_t *records, uint8_t *group); /* 0x02f2c668 */
void processing_group630_selected_bytes_build(const uint8_t *inputs, uint8_t *group); /* 0x02f2cb40 */
void processing_stage_flags_refine(uint8_t *flags, uint32_t unused1, uint32_t unused2, const void *input); /* 0x02f33210 */
uint32_t processing_stage_record_index(uint32_t kind); /* 0x02f33678 */
void processing_stage_flags_build(void *input, uint32_t kind, uint32_t second); /* 0x02f336b4 */
void af_move_amount_split_core(int16_t amount, int16_t base, uint16_t code, int16_t subtract, int16_t extra, int16_t *part_a, int16_t *part_b); /* 0x02f33fd0 */
uint8_t af_move_gain_config_byte(uint32_t flag, uint32_t sel, uint32_t zero, uint32_t group, uint32_t code); /* 0x02f3413c */
void processing_iq_nibble_pair_set(int32_t selector, int32_t variant, uint32_t *out_a, uint32_t *out_b); /* 0x02f346f0 */
void processing_input_set_capture_mode(uint32_t *field, uint32_t value); /* 0x02f34bf0 */
void processing_film_index_from_fsim(uint32_t *film_index, uint32_t mode); /* 0x02f34dc0 */
void processing_mono_filter(void *arg0, uint32_t arg1); /* 0x02f34e9c */
void processing_input_lookup_344b520(uint32_t *out, uint32_t key); /* 0x02f34f68 */
void processing_input_set_level_from_thresholds(uint8_t *inputs, uint8_t value); /* 0x02f353c0 */
void processing_input_set_acros_flag(void *arg0, uint32_t arg1); /* 0x02f3578c */
void processing_input_set_color_chrome_effect(void *arg0, uint32_t arg1); /* 0x02f357a0 */
void processing_input_set_color_chrome_fx_blue(void *arg0, uint32_t arg1); /* 0x02f357c8 */
void processing_input_set_biased_level_124(uint8_t *inputs, int32_t value); /* 0x02f35cd8 */
void word_045b85e0_clear(void); /* 0x02f373d0 */
uint32_t imgdc_mode_class_number(uint64_t arg0); /* 0x02f37884 */
int32_t af_sensor_mode_profile_id(uint32_t sensor_mode); /* 0x02f378ac */
uint32_t imgdc_sensor_port_configure(uint32_t mode, uint16_t value, uint32_t index, uint32_t skip_lookup); /* 0x02f37fe0 */
uint32_t imgdc_channel_release_by_index(uint32_t index); /* 0x02f3807c */
void imgdc_status_register_write(uint32_t index); /* 0x02f38158 */
uint32_t imgdc_channel_value_a_set(uint32_t index); /* 0x02f381c8 */
uint32_t imgdc_channel_value_b_set(uint32_t index); /* 0x02f381f8 */
void imgdc_pending_flags_clear(void); /* 0x02f38664 */
void imgdc_callback_c87c(void); /* 0x02f389e8 */
void imgdc_regdump_refresh(void); /* 0x02f38b60 */
void imgdc_job_pre_setup(uint32_t arg1, uint32_t kind, const struct imgdc_job_config *config); /* 0x02f38e1c */
void imgdc_job_cb_d1f0(void); /* 0x02f3935c */
void imgdc_job_cb_d208(void); /* 0x02f39374 */
void imgdc_job_cb_d348(void); /* 0x02f394b4 */
void imgdc_job_cb_d360(void); /* 0x02f394cc */
void imgdc_stream_b_note_value(uint32_t value); /* 0x02f394e4 */
void imgdc_stream_engine_reset(void); /* 0x02f396f4 */
void dcf_transition_state1_to2(void); /* 0x02f39a24 */
uint32_t imgdc_stream_engine_stop(void); /* 0x02f39ae0 */
void imgdc_stream_b_hw_setup(uint32_t step); /* 0x02f39d1c */
void imgdc_callback_dd44(void); /* 0x02f39eb0 */
uint32_t imgdc_stream_issue_request(uint64_t request); /* 0x02f39fa4 */
uint32_t imgdc_snapshot_a_apply(void *record); /* 0x02f3a10c */
uint32_t imgdc_snapshot_b_apply(void *record); /* 0x02f3a1c4 */
uint32_t imgdc_stream_job_submit(const uint64_t *job, uint64_t unused, int32_t take_lock, int32_t keep_bit2); /* 0x02f3a4bc */
uint32_t imgdc_stream_a_stop(void); /* 0x02f3aa44 */
uint32_t imgdc_frame_byte_size(const uint32_t pair[2], uint32_t format, uint64_t unused_3, uint32_t out[2]); /* 0x02f3ab98 */
uint32_t imgdc_stream_b_start(const struct ImgdcStreamBRequest *request, void (*done)(uint32_t status)); /* 0x02f3ae2c */
uint32_t imgdc_stream_b_rearm(uint64_t buffer); /* 0x02f3b00c */
void imgdc_stream_e_mark_pending(void); /* 0x02f3d4e4 */
uint32_t imgdc_stream_e_stop(void); /* 0x02f3d558 */
uint32_t imgdc_region_params_get(uint32_t region_mask, uint64_t stream, uint64_t input_region1, uint64_t input_region0, uint64_t input_region2, uint64_t unused_6, uint64_t input_region5, void *out); /* 0x02f3d8e4 */
uint32_t imgdc_state_param_set(uint32_t kind, int32_t value); /* 0x02f3dec0 */
void af_rect_quad_zero_3arg(uint32_t arg0, uint32_t arg1, uint32_t out[4]); /* 0x02f3e140 */
void af_rect_quad_zero(int32_t mode_code, uint32_t aux, uint32_t zero, uint32_t out[4]); /* 0x02f3e154 */
uint8_t imgdc_state_byte_6c(void); /* 0x02f3e3d8 */
uint64_t imgdc_state_qword_78(void); /* 0x02f3e3e4 */
uint32_t imgdc_stream_a_state_get(void); /* 0x02f3e4bc */
uint32_t imgdc_stream_e_state_get(void); /* 0x02f3e4c8 */
uint32_t imgdc_stream_c_word_67c_get(void); /* 0x02f3e4ec */
void imgdc_stream_b_state_get(void); /* 0x02f3e4f8 */
uint32_t af_index_term_row_fetch(uint32_t value, uint32_t *row_out); /* 0x02f3e538 */
void af_imgdc_frame_request_notify(uint32_t value); /* 0x02f3e574 */
uint32_t imgdc_current_mode_get(void); /* 0x02f3e5b4 */
uint32_t imgdc_config_class_for_index(uint32_t index); /* 0x02f3e5c0 */
int32_t af_index_term_gate_percent(uint32_t word, int32_t lens_check); /* 0x02f3e7b8 */
void af_display_timing_get(uint32_t display_class, struct AfDisplayTiming *out); /* 0x02f3e8d0 */
void af_display_class_and_rate(uint32_t flag, uint32_t mode, uint64_t unused, uint32_t variant, uint32_t *out_class, uint32_t *out_rate); /* 0x02f3ea84 */
uint64_t imgdc_stream_snapshot_params(void); /* 0x02f3ec08 */
uint64_t imgdc_stream_read_status(void); /* 0x02f3ec70 */
uint32_t af_move_extra_amount_forward(uint32_t value, int32_t position); /* 0x02f3ed98 */
void imgdc_start_step_2c40(void); /* 0x02f3edac */
uint32_t imgdc_stream_engine_start(void); /* 0x02f3ee1c */
void imgdc_mode_record_get(uint8_t *out); /* 0x02f3f1e8 */
void imgdc_slot_setup_block_build(uint8_t *block); /* 0x02f3f334 */
uint32_t imgdc_state_b_word0(void); /* 0x02f3f5ac */
uint32_t imgdc_mode_readout_word(uint32_t sensor_mode); /* 0x02f3f688 */
void imgdc_frame_record(const void *frame, const void *record); /* 0x02f3f864 */
void imgdc_change_record(uint64_t mask, const void *block); /* 0x02f3f990 */
void imgdc_stream_b_engine_callback(void); /* 0x02f40764 */
void imgdc_region1_geometry(uint64_t request, uint64_t settings, uint32_t *geometry); /* 0x02f41140 */
int32_t imgdc_mode_table_handle(uint32_t sensor_mode); /* 0x02f411a8 */
uint32_t af_display_period_scaled(uint32_t display_class, uint32_t scale); /* 0x02f411d4 */
void imgdc_job_pair_get(uint8_t **job_a, uint8_t **job_b); /* 0x02f41d74 */
void af_readout_window_limits(uint32_t display_class, uint32_t key_index, uint32_t variant, const uint16_t *aspect, uint32_t row_index, uint32_t kind, struct af_readout_window_limits *out); /* 0x02f42438 */
void imgdc_mvrec_copy_out(struct imgdc_mvrec_out *dst, uint32_t *status_out, const struct imgdc_mvrec_src *src, uint32_t unused_x3, const uint32_t *words); /* 0x02f42650 */
void af_index_term_state_reset(void); /* 0x02f44258 */
uint32_t processing_sensor_mode_kind_is_0(uint32_t sensor_mode); /* 0x02f44ab0 */
int16_t processing_move_extra_gain_log2_hundredths(void); /* 0x02f44c14 */
uint8_t af_index_term_row_from_value(uint32_t value); /* 0x02f45248 */
uint32_t af_index_term_profile_usable(void); /* 0x02f453e8 */
uint32_t af_index_term_row_enabled(uint32_t row); /* 0x02f45478 */
int32_t af_index_term_gate_percent_select(int32_t word, int32_t lens_check); /* 0x02f45e7c */
uint64_t imgdc_gain_scale_a(uint32_t param_1, uint64_t param_2); /* 0x02f463d0 */
uint32_t imgdc_gain_scale_b(uint32_t param_1, uint64_t param_2, int32_t param_3); /* 0x02f4653c */
void imgdc_entry_normalize(int64_t param_1); /* 0x02f466a8 */
void imgdc_mode_query(uint32_t sensor_mode, uint32_t word, uint32_t scale_flag, uint32_t out[2], uint32_t mode_a, uint32_t mode_b); /* 0x02f48384 */
int32_t imgdc_mode_supported(uint32_t sensor_mode); /* 0x02f4b878 */
uint8_t af_index_term_tier(uint32_t sensor_mode, uint32_t mode_code, uint16_t flags); /* 0x02f4bda4 */
uint32_t processing_live_view_mode_gate(uint32_t a, uint32_t b, uint32_t c); /* 0x02f4c00c */
void imgdc_stream_window(uint32_t stream_id, struct ImgdcStreamWindow *window); /* 0x02f4c6c0 */
void imgdc_region_query(uint32_t max_cell, const struct ImgdcRegionStream *stream, const struct ImgdcRegionQueryInput *input, struct ImgdcRegionGrid *out); /* 0x02f4c748 */
void imgdc_region_probe_clamp(uint32_t stream_id, struct ImgdcProbeRect *probe, uint32_t gap[2], uint32_t count_x, uint32_t count_y, uint32_t origin_mode); /* 0x02f4ca34 */
uint32_t imgdc_region_probe_adjust(uint32_t stream_id, uint32_t value); /* 0x02f4ccac */
void imgdc_buffer_addresses_init(void); /* 0x02f4cd28 */
uint32_t imgdc_block_c_refresh(uint32_t device, const uint32_t *block); /* 0x02f4ce94 */
uint32_t imgdc_block_ebe2_refresh(uint32_t device, const uint8_t *block); /* 0x02f4cf28 */
void imgdc_region_168c_read(const uint32_t *device, const uint8_t *input_block, int16_t *out); /* 0x02f4cff0 */
void imgdc_region7_read(const void *stream, uint16_t *out); /* 0x02f4d160 */
void imgdc_region8_read(const void *stream, uint16_t *out); /* 0x02f4d200 */
void imgdc_region9_read(const void *stream, uint16_t *out); /* 0x02f4d2a0 */
void imgdc_region10_read(const void *stream, uint16_t *out); /* 0x02f4d340 */
void imgdc_region11_read(const void *stream, uint16_t *out); /* 0x02f4d3e0 */
void imgdc_region12_read(const void *stream, uint16_t *out); /* 0x02f4d48c */
void imgdc_region13_read(const void *stream, uint16_t *out); /* 0x02f4d538 */
void imgdc_region14_read(const void *stream, uint16_t *out); /* 0x02f4d5f4 */
void imgdc_region15_read(const void *stream, uint16_t *out); /* 0x02f4d6b0 */
void imgdc_region16_read(const void *stream, uint16_t *out); /* 0x02f4d778 */
void imgdc_region20_read(const void *stream, uint16_t *out); /* 0x02f4d810 */
void imgdc_grid_commit_count(uint8_t count, uint8_t *block); /* 0x02f4e0e4 */
void imgdc_grid_read(const uint32_t *stream, const uint32_t *region0, uint8_t *rows_cols, int16_t *block); /* 0x02f4e130 */
uint32_t imgdc_block_b_refresh(uint32_t device, const uint32_t *mode, const struct ImgdcBlockB *block); /* 0x02f4e9c8 */
uint32_t imgdc_state_param_apply(void *state, uint32_t kind, uint32_t value); /* 0x02f4edc0 */
uint32_t imgdc_scaled_table_value(uint16_t level, uint32_t row, uint32_t column, uint32_t offset, uint32_t key); /* 0x02f4f280 */
void imgdc_slot_params_build(uint32_t *param_1, uint32_t *param_2, uint32_t *param_3, uint32_t param_4, uint32_t param_5, uint32_t param_6, uint32_t param_7, uint64_t param_8); /* 0x02f51ed0 */
void imgdc_slot_frame_build(uint32_t slot_kind, uint64_t first, uint64_t second, const uint8_t *record, uint32_t use_alt, uint32_t mask, uint64_t extra, uint32_t mode, uint8_t *tail); /* 0x02f54000 */
uint32_t imgdc_job_byte_8bcb_or_5(uint32_t value); /* 0x02f55394 */
void imgdc_job_fill(uint32_t kind, uint64_t base, uint64_t word_8, uint32_t mode); /* 0x02f553e8 */
void imgdc_job_noop(uint32_t kind, uint64_t address); /* 0x02f5563c */
int32_t imgdc_job_differs(const uint64_t *job); /* 0x02f55640 */
void imgdc_request_stage_mode(const struct ImgdcState *request, uint32_t flag); /* 0x02f55b14 */
void imgdc_request_stage_value_04(const struct ImgdcState *request, uint32_t flag); /* 0x02f5600c */
void imgdc_request_stage_value_06(const struct ImgdcState *request, uint32_t flag); /* 0x02f561c8 */
void imgdc_request_stage_word_08(const struct ImgdcState *request); /* 0x02f5637c */
void imgdc_request_stage_lens_code(const struct ImgdcState *request, uint32_t flag); /* 0x02f5639c */
void imgdc_request_stage_word_14(const struct ImgdcState *request, uint32_t flag); /* 0x02f5646c */
void imgdc_request_stage_words_1c(const struct ImgdcState *request, uint32_t flag); /* 0x02f56600 */
void imgdc_request_stage_word_30(const struct ImgdcState *request, uint32_t flag); /* 0x02f56780 */
void imgdc_request_stage_word_34(const struct ImgdcState *request, uint32_t flag); /* 0x02f567e0 */
void imgdc_request_stage_value_38(const struct ImgdcState *request, uint32_t flag); /* 0x02f56848 */
void imgdc_request_stage_qword_40(const struct ImgdcState *request); /* 0x02f568d4 */
void imgdc_request_stage_value_6a(const struct ImgdcState *request, uint32_t flag); /* 0x02f5694c */
void imgdc_stage_field_50(const void *record); /* 0x02f56a80 */
void imgdc_stage_field_52(const void *record); /* 0x02f56aa0 */
void imgdc_stage_field_54(const void *record); /* 0x02f56ac0 */
void imgdc_stage_field_58(const void *record); /* 0x02f56ae0 */
void imgdc_stage_log_ratio_82(const void *record, uint32_t apply); /* 0x02f56b00 */
void imgdc_stage_log_ratio_80(const void *record, uint32_t apply); /* 0x02f56c5c */
void imgdc_stage_field_84(const void *record, uint32_t apply); /* 0x02f56df0 */
void imgdc_stage_field_86(const void *record, uint32_t apply); /* 0x02f56ecc */
void imgdc_stage_field_88(const void *record, uint32_t apply); /* 0x02f56f58 */
void imgdc_stage_field_6c(const void *record); /* 0x02f56fbc */
void imgdc_stage_pair_70(const void *record); /* 0x02f56fdc */
void imgdc_stage_pair_78(const void *record); /* 0x02f57020 */
void imgdc_stage_field_5c(const void *record, uint32_t apply); /* 0x02f57064 */
void imgdc_stage_word_60(const void *record, uint32_t apply); /* 0x02f571a4 */
void imgdc_stage_word_64(const void *record, uint32_t apply); /* 0x02f5725c */
void imgdc_stage_field_68(const void *record, uint32_t apply); /* 0x02f57314 */
void imgdc_stage_field_8c(const void *record); /* 0x02f5737c */
void imgdc_stage_field_90(const void *record); /* 0x02f5739c */
void imgdc_stage_field_9c(const void *record, uint32_t apply); /* 0x02f573bc */
void imgdc_stage_field_a0(const void *record); /* 0x02f5746c */
void imgdc_stage_field_b4(const void *record); /* 0x02f5748c */
void imgdc_stage_field_b8(const void *record); /* 0x02f574ac */
void imgdc_stage_field_94(const void *record); /* 0x02f574cc */
void imgdc_stage_field_98(const void *record); /* 0x02f574ec */
void imgdc_stage_pair_ac(const void *record, uint32_t apply); /* 0x02f5750c */
void imgdc_stage_field_bc(const void *record); /* 0x02f57584 */
void imgdc_stage_field_18(const void *record, uint32_t apply); /* 0x02f575a4 */
void imgdc_stage_field_10(const void *record, uint32_t apply); /* 0x02f576cc */
void imgdc_stage_field_f4(const void *record); /* 0x02f57758 */
void imgdc_stage_field_f8(const void *record, uint32_t apply); /* 0x02f57778 */
void imgdc_stage_halves_fc(const void *record); /* 0x02f577dc */
void imgdc_stage_block_c0(const void *record, uint32_t apply); /* 0x02f5780c */
void imgdc_stage_field_a4(const void *record); /* 0x02f579c4 */
void imgdc_stage_field_a8(const void *record); /* 0x02f579e4 */
void imgdc_stage_field_100(const void *record); /* 0x02f57a04 */
void imgdc_stage_field_104(const void *record); /* 0x02f57a8c */
void imgdc_stage_field_108(const void *record); /* 0x02f57aac */
void imgdc_stage_field_10c(const void *record); /* 0x02f57acc */
void imgdc_level_store_mark_pending(const void *unit, uint32_t enable); /* 0x02f588fc */
uint32_t imgdc_word_store_mark_pending(const void *unit, uint32_t enable); /* 0x02f597cc */
void imgdc_request_stage_b(const void *record, uint32_t apply); /* 0x02f5993c */
void imgdc_stage_b_request(void *record); /* 0x02f59c2c */
void imgdc_stage_qword_48(const void *record, uint32_t apply); /* 0x02f59c44 */
void imgdc_stage_a_request(void *record); /* 0x02f59f74 */
uint32_t imgdc_clear_flag_3e30_bit0(void); /* 0x02f5a05c */
uint32_t imgdc_enable_163c_set(void); /* 0x02f5a0c8 */
uint32_t imgdc_pending_snapshot_flush(void); /* 0x02f5a11c */
void imgdc_request_frame_mode_fill(void *frame, uint32_t mode, uint32_t value); /* 0x02f5a594 */
uint32_t imgdc_all_streams_idle(void); /* 0x02f5b290 */
uint32_t imgdc_streams_b_to_e_idle_a_gated(void); /* 0x02f5b2e4 */
uint32_t imgdc_stream_e_idle(void); /* 0x02f5b35c */
uint32_t imgdc_registers_refresh(uint8_t kind, uint32_t guard); /* 0x02f5b370 */
uint32_t imgdc_stream_e_stop_ready(void); /* 0x02f5b8f8 */
int32_t imgdc_job_submit(uint32_t device, uint64_t flags, void *job, uint32_t extra); /* 0x02f5b93c */
int32_t imgdc_channel_halt(uint32_t device, uint64_t mask); /* 0x02f5b9d4 */
uint64_t imgdc_stream_e_stop_channels(void); /* 0x02f5bbe8 */
void imgdc_request_flag_set(uint32_t value); /* 0x02f5be98 */
void imgdc_trace_call(uint32_t call_id, uint32_t trace_class, uint32_t entering); /* 0x02f5bf34 */
uint32_t imgdc_stream_e_class(void); /* 0x02f5bf38 */
void imgdc_request_frame_init(void *frame); /* 0x02f5bf88 */
uint32_t imgdc_stream_e_refresh_4(void); /* 0x02f5c450 */
uint32_t imgdc_word_is_one(uint32_t value); /* 0x02f5c8fc */
uint32_t imgdc_job_alt_mode_active(uint32_t mode); /* 0x02f5d8dc */
uint32_t imgdc_job_alt_mode_bit(uint32_t alt_mode_active); /* 0x02f5d928 */
void imgdc_slot_table_prepare(uint16_t *param_1); /* 0x02f5d938 */
void imgdc_slot_tables_combine(int32_t param_1, int32_t param_2, uint32_t *param_3, int64_t param_4, int64_t param_5); /* 0x02f5da9c */
uint64_t imgdc_change_mask_value(void); /* 0x02f5db44 */
void imgdc_slot_finish_a(void); /* 0x02f5dcdc */
void imgdc_slot_table_finish(int64_t param_1, int32_t param_2); /* 0x02f5dd84 */
void imgdc_active_release_61f58(void); /* 0x02f5e0c4 */
void imgdc_active_release_61f9c(void); /* 0x02f5e108 */
void imgdc_active_release_61fe0(void); /* 0x02f5e14c */
void imgdc_active_release_62024(void); /* 0x02f5e190 */
void imgdc_active_release_62068(void); /* 0x02f5e1d4 */
void imgdc_active_release_620ac(void); /* 0x02f5e218 */
void imgdc_active_release_620f0(void); /* 0x02f5e25c */
void imgdc_active_release_62134(void); /* 0x02f5e2a0 */
void imgdc_active_release_62178(void); /* 0x02f5e2e4 */
void imgdc_slot_record_init(int32_t param_1, int32_t param_2, uint64_t *param_3, uint64_t *param_4); /* 0x02f5eaac */
void imgdc_slot_tables_build(uint32_t *block_f0, uint32_t mode, uint32_t count_a, uint32_t count_b, const struct slot_measure *measure_a, uint64_t measure_b_low, uint64_t measure_b_high, uint8_t *block_170, struct slot_record *record_a0, struct slot_table_88 *table_88, struct slot_table_f0 *table_f0, uint32_t *value_out); /* 0x02f5f2d8 */
void imgdc_slot_measure_b(int16_t param_1, int16_t param_2, uint32_t param_3, uint16_t *param_4); /* 0x02f5f4b4 */
void imgdc_slot_measure_a(uint16_t *param_1, int32_t param_2); /* 0x02f5f590 */
uint32_t imgdc_resource_setup(void); /* 0x02f60594 */
uint32_t imgdc_resource_token_780_release(void); /* 0x02f60868 */
void imgdc_clear_flag_3e30_bit6(void); /* 0x02f608f8 */
uint32_t imgdc_set_flag_3e3c_bit0(void); /* 0x02f60958 */
uint32_t imgdc_clear_flag_3e3c_bit0(void); /* 0x02f609a4 */
void imgdc_step_648a0(void); /* 0x02f60a0c */
uint32_t imgdc_clear_flags_3e3d_bits2_3(void); /* 0x02f60ec8 */
void imgdc_set_flag_3e3c_bit5(void); /* 0x02f60f70 */
uint32_t imgdc_clear_flag_3e3c_bit5(void); /* 0x02f60fbc */
uint32_t imgdc_clear_flag_3e3c_bit6(void); /* 0x02f6106c */
uint32_t imgdc_helper_64f58(void); /* 0x02f610d0 */
uint32_t imgdc_clear_flag_3e3e_bit4(void); /* 0x02f6131c */
uint32_t imgdc_table_class_from_key(uint32_t table, uint32_t index); /* 0x02f61564 */
void imgdc_slot_counts(int32_t param_1, uint32_t param_2, uint32_t *param_3, uint32_t *param_4); /* 0x02f61648 */
uint32_t imgdc_clear_flag_3e3d_bit6(void); /* 0x02f61b28 */
uint32_t imgdc_streams_a_to_e_idle(void); /* 0x02f61b8c */
uint32_t imgdc_enable_1640_streams_idle(void); /* 0x02f61bc4 */
uint32_t imgdc_enable_1658_streams_c_d_e_idle(void); /* 0x02f61c48 */
void imgdc_slot_setup_block_fill(uint8_t *block); /* 0x02f61ea0 */
uint32_t imgdc_clear_flag_3e3d_bit1(void); /* 0x02f630a0 */
void imgdc_set_flag_3e3c_bit3(void); /* 0x02f63108 */
uint32_t imgdc_clear_flag_3e3c_bit3(void); /* 0x02f63208 */
uint32_t imgdc_request_drop_3e3d_b4(void); /* 0x02f633dc */
uint32_t imgdc_request_drop_3e3d_b5(void); /* 0x02f63490 */
uint32_t imgdc_request_drop_3e3d_b7(void); /* 0x02f63620 */
uint32_t imgdc_request_drop_3e3e_b0(void); /* 0x02f636fc */
uint32_t imgdc_request_drop_3e3e_b1(void); /* 0x02f63888 */
uint32_t imgdc_request_drop_3e3e_b3(void); /* 0x02f63a48 */
uint32_t imgdc_request_drop_3e3c_b1(void); /* 0x02f63bd4 */
void imgdc_set_flag_3e3c_bit2(void); /* 0x02f63c3c */
uint32_t imgdc_request_drop_3e3c_b2(void); /* 0x02f63d60 */
uint32_t imgdc_request_drop_3e3c_b7(void); /* 0x02f63e14 */
uint32_t imgdc_request_drop_3e3d_b0(void); /* 0x02f63ec8 */
uint32_t imgdc_request_drop_3e3e_b2(void); /* 0x02f64054 */
void imgdc_flag_dispatch(void); /* 0x02f641b0 */
uint64_t imgdc_snapshot_result(uint16_t first, uint16_t second, uint16_t third); /* 0x02f6444c */
uint64_t imgdc_coeff_pair_from_table(const uint32_t *pair, uint32_t level); /* 0x02f645fc */
uint64_t imgdc_threshold_pair_from_config(uint32_t a, uint32_t b); /* 0x02f646b0 */
uint32_t af_lens_curve_scaled_value(int32_t row, int16_t position); /* 0x02f647b0 */
uint32_t imgdc_request_set_3e3f_b1(void); /* 0x02f6497c */
uint32_t imgdc_request_drop_3e3f_b1(void); /* 0x02f649c8 */
void imgdc_slot_apply(const void *block, void *setup); /* 0x02f64b78 */
int32_t imgdc_calc_arg(uint16_t param_1); /* 0x02f65b0c */
void imgdc_pending_3e33_b4_service(void); /* 0x02f661f8 */
void imgdc_step_6a2a8(void); /* 0x02f66420 */
uint32_t imgdc_settings_block_submit(void); /* 0x02f66f60 */
void imgdc_change_prepare_a(uint64_t mask, void *block_pointer); /* 0x02f66f98 */
void imgdc_change_prepare_b(uint64_t mask, void *block); /* 0x02f6742c */
uint32_t imgdc_mode_regions_update_a(void); /* 0x02f67828 */
uint32_t imgdc_mode_regions_update_b(void); /* 0x02f6793c */
uint64_t imgdc_stream_e_update_regions(void); /* 0x02f67f10 */
uint64_t imgdc_stream_e_update_c(void); /* 0x02f681c4 */
void imgdc_region_probe_fill(uint32_t table_index, uint32_t stream_id, struct imgdc_region_probe *probe, void *limits_out, uint32_t aux); /* 0x02f68440 */
void af_rect_scale_centered(const uint32_t mapping[4], const uint32_t saved[2], uint32_t out[4]); /* 0x02f69404 */
uint32_t imgdc_stage_regions_prepare(uint32_t kind); /* 0x02f69864 */
uint32_t af_line_offset_snap(uint32_t arg, uint32_t scale_flag, uint32_t window, uint32_t extent, uint32_t size, uint32_t ratio_w, uint32_t ratio_h, uint8_t limit, uint32_t base, uint32_t half_a, uint32_t half_e); /* 0x02f699e8 */
int32_t af_line_offset_snap_short(uint32_t arg, uint32_t scale_flag, uint32_t window, uint32_t extent, uint32_t size, uint32_t ratio_w, uint32_t ratio_h, uint32_t limit, uint32_t base, uint32_t half_a, uint32_t half_e); /* 0x02f69bb4 */
void imgdc_register_snapshot_init(void); /* 0x02f69d6c */
void imgdc_register_snapshot_record(uint32_t slot); /* 0x02f69ee4 */
uint32_t af_raw_dump_save(uint32_t kind, const void *buffer, uint32_t size, uint16_t stamp[2]); /* 0x02f6a6d8 */
uint32_t frame_mode_get(void); /* 0x02f6aef8 */
void s53c_read_statistics_flag(uint32_t *enabled); /* 0x02f6b09c */
int8_t body_unit_variant(void); /* 0x02f6b384 */
int32_t device_u16_triple_read(uint16_t *first, uint16_t *second, uint16_t *third); /* 0x02f6b3ac */
void module_02270a08_reset(void); /* 0x02f6b64c */
uint16_t shared_halfword_0261c93a_read(void); /* 0x02f6b780 */
uint32_t s53c_reset_display_buffers(void); /* 0x02f6bcf8 */
uint32_t s53c_bank_release_if_idle(uint32_t kind); /* 0x02f6bef0 */
void imgdc_register_channel_handler(uint32_t channel, void *handler); /* 0x02f6c73c */
int32_t af_status_probe_class(void); /* 0x02f6c7a8 */
uint64_t imgdc_select_channel(uint64_t channel); /* 0x02f6c840 */
_Bool imgdc_pick_channel(uint32_t index); /* 0x02f6cd28 */
void frame_register_write(uint32_t index, uint32_t value); /* 0x02f6d0bc */
void frame_register_read(uint32_t index, uint32_t *value); /* 0x02f6d0d0 */
void release_table_slot0_locked(void); /* 0x02f6d108 */
void af_detection_entries_rescale(void *dest, const uint32_t *from, const uint32_t *to); /* 0x02f6d178 */
void af_rect_intersect_relative(const struct AfRect *a, struct AfRect *b); /* 0x02f6d1bc */
uint32_t af_selector_or_zero(uint32_t selector); /* 0x02f6d2e8 */
uint32_t af_detection_module_request(uint64_t id, void *request, int32_t param, uint8_t *reply); /* 0x02f6d870 */
int32_t af_sensor_mode_aspect_is_not_3_4(uint32_t sensor_mode); /* 0x02f6d8c8 */
void af_detection_reply_unpack(uint32_t *dest, const uint8_t *reply); /* 0x02f6d900 */
void af_detection_set_temperature_offset(int32_t value); /* 0x02f6db48 */
uint64_t af_set_hw_target_offset(uint16_t value); /* 0x02f6db58 */
void af_detection_request_start(int32_t mode, uint32_t arg1, uint64_t arg2); /* 0x02f6db7c */
void af_box_transform_query(const uint32_t *box, uint32_t selector, int32_t mode, uint32_t *out); /* 0x02f6de4c */
_Bool af_detection_pair_is_primary(const uint16_t pair[2]); /* 0x02f6dfa4 */
void af_detection_window_fit(uint32_t out[10], uint32_t id, const uint8_t *block, const void *saved); /* 0x02f6e034 */
uint32_t af_detection_region_query(void *config, uint32_t param, int32_t *request, void *result); /* 0x02f6e1b0 */
_Bool compare_packed_pair_default(uint32_t first_descriptor, int32_t first_index, uint32_t second_descriptor, int32_t second_index); /* 0x02f6e96c */
void af_detection_snapshot_read(uint32_t *out_word, uint64_t *out_block); /* 0x02f6e99c */
uint32_t af_detection_temperature_step_level(void); /* 0x02f6e9d8 */
uint32_t scale_halfword_by_config_factor(uint32_t mode, uint32_t table_row, uint32_t flag_a, uint32_t flag_b, uint32_t flag_c, uint32_t count, uint16_t *value); /* 0x02f6ead4 */
void af_state_reset_for_mode(uint32_t mode); /* 0x02f6fea8 */
uint32_t ptp_prop_value_to_code(uint32_t value, int32_t flag, uint32_t mask, uint32_t *out); /* 0x02f713f4 */
uint32_t af_sensor_mode_scale_is_1_or_2(uint32_t sensor_mode); /* 0x02f72158 */
int32_t imgdc_teardown_step_6340(void); /* 0x02f724b8 */
int32_t af_mode_group_index(int32_t mode, uint32_t *group_out); /* 0x02f724dc */
void af_move_amount_split(int64_t amount, void *part_a, void *part_b, int16_t base, uint16_t b88, int16_t subtract, int16_t extra); /* 0x02f72514 */
uint32_t ptp_prop_level_index_to_signed(uint32_t value, int32_t *out); /* 0x02f72564 */
uint32_t processing_map_color_chrome_effect(uint32_t value, uint32_t *out); /* 0x02f72a4c */
uint32_t processing_map_color_chrome_fx_blue(uint32_t value, uint32_t *out); /* 0x02f72a94 */
_Bool af_value_is_4_and_flag_set(int32_t value, int32_t one); /* 0x02f72b90 */
uint8_t af_move_extra_gain_byte(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f); /* 0x02f72ba0 */
uint32_t log2_hundredths(uint32_t value, uint16_t *out); /* 0x02f72ec4 */
float libm_log10f(float value); /* 0x02f72f88 */
float libm_log2f(float value); /* 0x02f72fb4 */
int32_t log2_hundredths_ratio(uint32_t a, uint32_t b); /* 0x02f73048 */
uint32_t apex_linear_factor(int16_t ev); /* 0x02f73114 */
uint64_t imgdc_slot_exp_scale(int16_t param_1); /* 0x02f73180 */
int32_t divide_round_away_from_zero(int32_t a, int32_t b); /* 0x02f73398 */
int32_t divide_truncating_zero_safe(int32_t value, int32_t divisor); /* 0x02f733c4 */
uint32_t af_temperature_index_from_config(int16_t value); /* 0x02f733fc */
void af_drive_position_config_read(uint8_t *index, uint16_t *half_a, uint16_t *half_b); /* 0x02f73420 */
uint32_t af_drive_mode_code_from_config(void); /* 0x02f7349c */
uint32_t af_drive_mode_code_from_config_190a(void); /* 0x02f734d4 */
void log_message_if_enabled(const char *tag, uint32_t kind, const void *payload); /* 0x02f736b8 */
void timer_channel_latch_clear(void); /* 0x02f73718 */
void af_timer_channel_latch(uint32_t channel); /* 0x02f7373c */
void log_tagged_value(const char *tag, uint64_t value); /* 0x02f738a0 */
int32_t af_temperature_index_clamp(int16_t value); /* 0x02f73a28 */
void s53c_format_hexadecimal(int8_t *param_1, uint32_t param_2, int8_t param_3); /* 0x02f73ac0 */
int32_t s53c_render_temperature_row(uint8_t param_1, uint8_t param_2, uint32_t param_3, int64_t param_4); /* 0x02f73b1c */
void s53c_initialize_diagnostics(void); /* 0x02f73e0c */
void sensor_ccd_record_leave_state2(void); /* 0x02f73f0c */
void s53c_format_diagnostic_description(uint32_t sensor_mode); /* 0x02f73f5c */
void imgdc_trace_record_aperture(uint32_t row, uint32_t code); /* 0x02f74150 */
void imgdc_trace_record_7cc(uint32_t value); /* 0x02f74198 */
void imgdc_trace_record_7a2(int16_t value); /* 0x02f741b0 */
void imgdc_trace_record_7a4(int16_t value); /* 0x02f741cc */
void sensor_ccd_write_record(uint32_t flag, uint16_t code, int16_t value); /* 0x02f741e8 */
void imgdc_trace_record_7b4(const uint16_t h[3]); /* 0x02f74214 */
void imgdc_trace_record_7bc(const uint16_t h[4]); /* 0x02f7424c */
void imgdc_trace_record_7ca(int16_t value); /* 0x02f742a0 */
void imgdc_trace_record_7c6(int16_t value); /* 0x02f742bc */
void imgdc_trace_record_7b0(uint32_t value); /* 0x02f742d8 */
void s53c_render_diagnostic_packet(struct s53c_diagnostic_packet *packet); /* 0x02f74324 */
void s53c_diagnostic_timer_render(void); /* 0x02f759b8 */
void s53c_show_diagnostic_text(const char *text); /* 0x02f759e4 */
void s53c_start_diagnostic_timer(void); /* 0x02f75a44 */
void profile_transition_apply_if_enabled(const char *text); /* 0x02f75ac0 */
void af_paf_window_mode(const struct AfPafWindow *window, uint8_t *mode, uint8_t *paired); /* 0x02f75eb4 */
void buffer_table_04da0150_init(void); /* 0x02f75f58 */
void af_paf_correlation_start(void (*done)(const uint8_t *result), const uint8_t *request); /* 0x02f75f98 */
uint64_t af_paf_correlation_finished(void); /* 0x02f76710 */
void af_phase_subarea_geometry(const uint8_t *config, uint8_t parity, uint32_t row_group, uint32_t column_pair, uint8_t slice, int32_t out[11]); /* 0x02f76738 */
int32_t af_paf_device_busy(void); /* 0x02f76818 */
void af_paf_release_slot(uint32_t slot); /* 0x02f76840 */
void af_paf_frame_begin(void); /* 0x02f76854 */
uint32_t sensor_lane_selector(uint8_t lane); /* 0x02f76c44 */
uint32_t sensor_tg_snapshot_outputs(uint32_t lane, uint32_t channel, struct SensorTgSnapshot *snapshot); /* 0x02f76e74 */
void sensor_tg_channel10_timer_callback(void); /* 0x02f76fdc */
void sensor_tg_channel01_timer_callback(void); /* 0x02f77018 */
void sensor_tg_channel00_timer_callback(void); /* 0x02f77054 */
uint32_t sensor_tg_set_output_flag(void); /* 0x02f7719c */
uint32_t sensor_tg_send_zero_request(void); /* 0x02f771e0 */
uint32_t sensor_ccd_block_apply_primary(struct SensorCcdBlock *block); /* 0x02f772a8 */
uint32_t sensor_ccd_block_apply_secondary(struct SensorCcdBlock *block); /* 0x02f77384 */
uint32_t sensor_tg_set_channel_enable(uint32_t lane, uint32_t channel, int32_t setting); /* 0x02f78c6c */
uint32_t sensor_tg_reset_channel_mode(uint32_t lane, uint32_t channel); /* 0x02f793f4 */
uint32_t sensor_tg_configure_outputs(int32_t lane, int32_t channel, const uint8_t *record, uint64_t callback_address); /* 0x02f79778 */
uint32_t sensor_set_lane_control_bits(int32_t include_extra_lanes, int32_t setting); /* 0x02f79f08 */
uint32_t sensor_set_lane_config_bit24(int32_t setting); /* 0x02f7a9a0 */
uint32_t sensor_set_lane_control_bit20(int32_t setting); /* 0x02f7ab54 */
void af_frame_stream_source_words(uint64_t source, uint32_t words[6]); /* 0x02f7acb4 */
uint32_t af_exposure_limit_scale(uint32_t group, uint32_t value, uint32_t flag); /* 0x02f7ad50 */
void af_exposure_triple_override(int32_t kind, uint64_t unused, uint16_t *out); /* 0x02f7b22c */
void af_exposure_step_gains(int32_t a, int32_t b, uint16_t out[3]); /* 0x02f7b2d0 */
void af_exposure_class_gains(uint32_t arg, uint16_t out[2]); /* 0x02f7b5f0 */
void af_exposure_triple_scale(const uint16_t *in, uint32_t a, uint32_t b, uint16_t *out, uint32_t c); /* 0x02f7b740 */
void af_exposure_triple_limit(uint32_t group, uint16_t v[3], uint32_t masks[2], uint32_t value, uint32_t flag); /* 0x02f7b964 */
void af_exposure_limit_apply(uint64_t unused, const void *buffer, uint32_t value, void *dest, uint8_t *byte_out, int16_t limit, uint8_t *record, int32_t record_select, uint32_t flag); /* 0x02f7be98 */
void af_halfword_arg_forward(uint16_t half, uint16_t arg, void *out6, uint32_t zero); /* 0x02f7c29c */
uint32_t af_mode_code_validate(uint32_t code); /* 0x02f7c2b8 */
uint32_t af_subject_kind_table_lookup(uint32_t subject); /* 0x02f7c314 */
uint32_t imgdc_config_value_select(uint32_t a, uint32_t b, int16_t c, uint32_t variant, uint32_t d, uint32_t e, uint32_t flag); /* 0x02f7c630 */
uint32_t imgdc_mode_row_byte(uint32_t arg0); /* 0x02f7d0ec */
uint8_t imgdc_mode_scale_divisor(uint32_t sensor_mode); /* 0x02f7d14c */
uint32_t af_cell_den_scale_factor(uint32_t sensor_mode); /* 0x02f7d184 */
int16_t sensor_mode_position_offset(uint32_t mode); /* 0x02f7d1ec */
uint16_t sensor_mode_kind_position_offset(uint32_t kind); /* 0x02f7d220 */
uint16_t sensor_readout_param_by_frame(uint32_t frame); /* 0x02f7d274 */
uint8_t af_sensor_mode_byte_d(uint32_t sensor_mode); /* 0x02f7d2dc */
uint8_t af_sensor_mode_byte_e(uint32_t row); /* 0x02f7d2f8 */
uint8_t af_sensor_kind(uint32_t sensor_mode); /* 0x02f7d330 */
void af_sensor_mode_window_rect(uint32_t sensor_mode, uint32_t out[4], int raw); /* 0x02f7d34c */
void af_sensor_mode_class_byte_pair(uint32_t mode, uint8_t out[2]); /* 0x02f7d4ac */
uint8_t sensor_mode_geometry_row_byte(uint32_t sensor_mode, uint32_t variant); /* 0x02f7d504 */
struct af_plane_counts af_sensor_plane_counts(uint32_t area); /* 0x02f7d5c4 */
void af_sensor_base_size(uint32_t out[2]); /* 0x02f7d620 */
uint32_t af_sensor_mode_geometry_index(uint32_t id); /* 0x02f7d74c */
uint16_t af_cell_ratio_den(uint32_t sensor_mode, uint32_t scale_mode); /* 0x02f7d768 */
uint16_t af_cell_ratio_den_gated(uint32_t sensor_mode, uint32_t scale_mode); /* 0x02f7d7d8 */
uint8_t af_sensor_scale(uint32_t sensor_mode); /* 0x02f7d820 */
uint8_t af_sensor_ratio_den_raw(uint32_t sensor_mode); /* 0x02f7d850 */
uint32_t af_sensor_mode_scale_code(uint32_t sensor_mode); /* 0x02f7d880 */
uint32_t af_cell_num_scale_factor(uint32_t sensor_mode); /* 0x02f7d8c4 */
uint16_t af_cell_ratio_num(uint32_t sensor_mode, uint32_t scale_mode); /* 0x02f7d904 */
void af_area_quantum(uint32_t sensor_mode, uint32_t out[2]); /* 0x02f7d9ac */
int16_t af_move_offset_stub(uint32_t mode); /* 0x02f7db98 */
void af_sensor_mode_aspect_ratio(uint32_t mode, uint16_t out[2]); /* 0x02f7dbb0 */
uint8_t af_sensor_mode_class_byte_7(uint32_t mode); /* 0x02f7dbf4 */
uint32_t af_sensor_mode_flag_bit14(uint32_t sensor_mode); /* 0x02f7dc24 */
uint32_t imgdc_mode_row_word_10(uint32_t mode); /* 0x02f7dc78 */
uint32_t imgdc_mode_kind3_plain(uint32_t mode); /* 0x02f7dc9c */
_Bool af_sensor_mode_is_kind3_variant6(uint32_t sensor_mode); /* 0x02f7dcdc */
uint32_t imgdc_mode_is_kind3_flag06(uint32_t mode); /* 0x02f7dd74 */
_Bool af_sensor_mode_is_type3_variant7(uint32_t mode); /* 0x02f7ddd8 */
int32_t af_sensor_mode_is_type2_variant4(uint32_t sensor_mode); /* 0x02f7decc */
void af_geometry_record_first_quad(uint32_t sensor_mode, uint32_t out[4]); /* 0x02f7df10 */
uint8_t imgdc_mode_geometry_byte_14(uint32_t sensor_mode); /* 0x02f7e220 */
void af_active_area_origin(uint32_t sensor_mode, uint32_t scale_mode, uint32_t out[4]); /* 0x02f7e284 */
void af_grid_extents(uint32_t sensor_mode, uint32_t scale_mode, uint32_t ext[2]); /* 0x02f7e438 */
void imgdc_crop_apply_margin(uint8_t percent, uint32_t *span); /* 0x02f7e664 */
_Bool af_sensor_mode_phase_capable(uint32_t sensor_mode); /* 0x02f7e6e0 */
void af_crop_geometry(const struct AfCropRequest *request, int32_t map[8]); /* 0x02f7e76c */
uint32_t af_byte_above_one(uint32_t value); /* 0x02f7e9a0 */
void af_rect_convert(uint32_t from_mode, uint32_t from_scale, uint32_t to_mode, uint32_t to_scale, const uint32_t rect_in[4], uint32_t rect_out[4]); /* 0x02f7e9b0 */
uint32_t af_drive_value_preset_class(int16_t value, uint8_t *out_class); /* 0x02f7ea48 */
uint32_t imgdc_mode_match(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3); /* 0x02f7eacc */
uint32_t imgdc_mode_is_kind3_flag12(uint32_t sensor_mode); /* 0x02f7ebf4 */
uint32_t imgdc_mode_is_type2_variant4_flag12(uint32_t sensor_mode); /* 0x02f7ec28 */
uint32_t imgdc_mode_is_active(uint32_t mode); /* 0x02f7ec5c */
int32_t af_sensor_term_config_offset(void); /* 0x02f7eca0 */
void af_rect_fit_within(int32_t *inner, const int32_t *outer); /* 0x02f7ed68 */
uint32_t imgdc_pixels_to_row_bytes(uint32_t pixels, uint32_t format); /* 0x02f7ee14 */
void af_sensor_mode_class_row_copy(uint32_t mode, uint64_t out[2]); /* 0x02f7ee70 */
uint8_t imgdc_sensor_mode_pack_format(uint32_t sensor_mode); /* 0x02f7eedc */
uint32_t af_sensor_mode_class(uint32_t mode); /* 0x02f7ef24 */
uint32_t af_drive_mode_code_from_scratch(const int32_t *s); /* 0x02f7f138 */
uint32_t exposure_convert_class12(int16_t aperture_x10, uint32_t lens_value); /* 0x02f7f2ec */
uint32_t exposure_table_value(int16_t aperture_x10, uint32_t row); /* 0x02f7f3c8 */
uint32_t exposure_table_row_class0(uint32_t lens_value); /* 0x02f7f588 */
uint32_t exposure_convert_class0(int16_t aperture_x10, uint32_t lens_value, int32_t extra); /* 0x02f7f618 */
uint32_t exposure_table_row_class3(uint32_t lens_value); /* 0x02f7f6a4 */
uint32_t exposure_convert_class3(int16_t aperture_x10, uint32_t lens_value); /* 0x02f7f70c */
uint32_t exposure_convert_by_readout_class(uint32_t cls, int16_t aperture_x10, uint32_t lens_value, uint32_t extra); /* 0x02f7f73c */
uint32_t exposure_row_mode_code(uint32_t row); /* 0x02f7f784 */
int32_t af_line_row_word(uint32_t class_index); /* 0x02f7f880 */
uint32_t af_line_guard_short(void); /* 0x02f7f8a0 */
uint32_t af_line_guard_long(void); /* 0x02f7f8a8 */
_Bool af_sensor_mode_is_kind3_geometry_17(uint32_t sensor_mode); /* 0x02f7f8b0 */
_Bool af_sensor_mode_is_kind3_geometry_18_19(uint32_t sensor_mode); /* 0x02f7f8f4 */
int32_t af_sensor_variant_stub(void); /* 0x02f7f93c */
uint32_t imgdc_mode_is_kind_21(uint32_t arg0); /* 0x02f7f960 */
uint32_t imgdc_mode_in_range_f6(uint32_t value); /* 0x02f7f98c */
_Bool af_mode_code_is_0xd8(uint32_t word); /* 0x02f7f99c */
_Bool af_sensor_mode_alt_active(uint32_t sensor_mode); /* 0x02f7f9a8 */
_Bool af_sensor_mode_alt_variant(uint32_t mode); /* 0x02f7f9b8 */
uint32_t imgdc_mode_at_most_0xce(uint32_t mode); /* 0x02f7fa20 */
uint8_t af_frame_in_extra_flag_range(uint32_t frame); /* 0x02f7fc28 */
uint32_t exposure_query(uint32_t a, uint32_t b, uint32_t c, uint32_t d); /* 0x02f7ff28 */
_Bool af_sensor_mode_is_kind0_geometry_in_set(uint32_t sensor_mode); /* 0x02f7ff68 */
uint32_t exposure_table_apply_matching_row(int32_t value); /* 0x02f7fffc */
int32_t subjdc_request_predicate_b(void); /* 0x02f800bc */
uint32_t af_geometry_class_index(uint8_t class_byte); /* 0x02f800d4 */
uint32_t af_line_row_index(uint32_t sensor_mode); /* 0x02f80100 */
int32_t af_sensor_line_offset_total(uint32_t arg, uint32_t limit, int32_t add_flag); /* 0x02f80150 */
uint32_t af_sensor_line_offset_total_short(uint32_t sensor_mode, uint32_t limit, int32_t add_flag); /* 0x02f80258 */
uint32_t af_line_start_index_short(uint32_t limit, uint32_t kind, uint32_t arg, uint32_t word); /* 0x02f80368 */
uint32_t af_line_index_clamp(uint32_t limit, uint32_t mode, uint32_t arg, uint32_t word); /* 0x02f80490 */
uint8_t af_line_align_short(uint32_t arg); /* 0x02f805d0 */
uint8_t af_line_row_align_byte(uint32_t arg); /* 0x02f805f8 */
void af_line_row_halves_read(uint32_t sensor_mode, uint8_t value, uint32_t out[2]); /* 0x02f80670 */
uint32_t af_sensor_mode_readout_multiplier(uint32_t sensor_mode); /* 0x02f806f0 */
uint32_t af_sensor_mode_row_flag_14(uint32_t mode); /* 0x02f80804 */
uint32_t af_temperature_offset_difference(uint32_t arg0, uint32_t arg1); /* 0x02f808ac */
uint32_t af_frame_rate_tier_map(const uint8_t *tier); /* 0x02f80974 */
uint32_t af_sensor_class_clamp(uint32_t a, uint32_t c, uint32_t d); /* 0x02f809b8 */
int32_t af_sensor_class_remap(uint32_t cls); /* 0x02f809e8 */
int32_t af_sensor_class_resolve(uint32_t a, uint32_t c, uint32_t d); /* 0x02f80a70 */
uint32_t af_frame_rate_tier_from_value(int16_t value); /* 0x02f80ab8 */
int32_t af_sensor_term_config_lookup(uint32_t cls, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f); /* 0x02f80b2c */
int32_t af_sensor_term_for_class(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f); /* 0x02f80bec */
uint32_t af_value_is_3_or_4(uint32_t value); /* 0x02f80cec */
_Bool sensor_mode_combo_check(uint32_t cls, int32_t a, uint32_t b, uint32_t c, uint32_t d); /* 0x02f80d50 */
_Bool af_readout_combo_in_class_1_or_2(uint32_t cls, int32_t a, uint32_t b, uint32_t c, uint32_t d); /* 0x02f80d6c */
_Bool sensor_mode_combo_check_class2(uint8_t cls, uint64_t a); /* 0x02f80dc0 */
_Bool sensor_mode_is_0x12(int32_t sensor_mode); /* 0x02f80ddc */
uint32_t af_config_13901_is_one(void); /* 0x02f80de8 */
_Bool af_frame_state_flags_nonzero(uint32_t context); /* 0x02f80e10 */
_Bool af_flag_word_low_nibble_nonzero(uint64_t flags); /* 0x02f80e2c */
_Bool af_drive_record_flags_match(int32_t word_11b8, int32_t word_10a8, int32_t word_10bc); /* 0x02f80e38 */
void s53c_serialize_tagged_blocks(uint8_t *buffer, uint32_t capacity); /* 0x02f80e4c */
void af_drive_log_program_line_patterns(uint32_t a, uint32_t mode, uint32_t c, uint8_t d); /* 0x02f811dc */
void af_trace_position_set(uint32_t arg0); /* 0x02f81338 */
void debug_message_capture_store(uint8_t mark, uint32_t kind, uint32_t index, const struct DebugMessage *message); /* 0x02f8134c */
void af_trace_focus_position_set(uint32_t arg0); /* 0x02f81fe8 */
void af_busy_count_release(void); /* 0x02f8205c */
void af_busy_count_acquire(void); /* 0x02f82088 */
uint32_t af_readout_combo_class_lookup(uint32_t row, uint32_t column); /* 0x02f820b4 */
uint32_t af_capture_mode_check_sensor_kind_2(int32_t lens_check, uint64_t unused_1, uint32_t word_02542464, uint64_t unused_3, int32_t word_6d8); /* 0x02f8210c */
void s53c_initialize_record_subsystems(void (*completion)(int32_t status)); /* 0x02f8219c */
void lens_queue_send_unit_update_flag0(uint32_t index, uint32_t value); /* 0x02f82a34 */
void capture_image_work_region_update(uint32_t operation); /* 0x02f835cc */
void af_code_to_value(uint16_t code, int16_t *out); /* 0x02f83690 */
int32_t af_machine_event_post(uint16_t event, uint64_t a, uint32_t b); /* 0x02f83cd4 */
uint8_t *af_start_block(void); /* 0x02f83d5c */
void *af_base_record_holder(void); /* 0x02f83e68 */
void af_machine0_notify(int32_t code); /* 0x02f84020 */
void af_ctl_callback_dispatch(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4); /* 0x02f84098 */
uint8_t *af_unit_table_entry(void); /* 0x02f843ac */
int af_current_mode_id(void); /* 0x02f843c8 */
void af_unit_active_tag_set(uint32_t value); /* 0x02f843e8 */
void af_unit_active_value_set(uint32_t value); /* 0x02f84408 */
void af_unit_snapshot_publish(void); /* 0x02f84468 */
uint8_t af_unit_flag_883e4(void); /* 0x02f8455c */
void af_ctl_request_callback(uint32_t mode, uint32_t row, uint32_t arg2); /* 0x02f84eec */
void af_unit_record_capture_or_restore(uint32_t context, struct AfUnitRecord *target, int32_t restore); /* 0x02f85818 */
void af_unit_record_snapshot_choose(uint32_t context, const struct AfUnitEntry *entry); /* 0x02f85890 */
void af_unit_table_reset_single(void); /* 0x02f85c50 */
void af_unit_event_dispatch(uint32_t context, int32_t event); /* 0x02f85c9c */
int32_t af_state_machine_engine_run(uint16_t machine, uint32_t arg0, uint32_t arg1); /* 0x02f8764c */
int af_machine6_post_event(int event, uint32_t context); /* 0x02f88f54 */
int32_t af_machine_0c_event_route(uint32_t arg0, uint32_t arg1); /* 0x02f8a2bc */
int32_t af_machine_0d_event_route(uint32_t arg0, uint32_t arg1); /* 0x02f8ae38 */
uint32_t af_machine26_post_event(uint32_t event, uint32_t token); /* 0x02f8cdbc */
int af_machine27_post_event(int event, uint32_t context); /* 0x02f8d668 */
int af_machine28_post_event(int event, uint32_t context); /* 0x02f8d918 */
int af_machine0_start_action(uint32_t event, uint32_t context); /* 0x02f8ec4c */
uint32_t af_machine0_result_dispatch(uint32_t event); /* 0x02f8ef58 */
uint32_t af_machine0_request_result(uint32_t event); /* 0x02f8f0d4 */
uint32_t af_machine0_slot3_notify(uint32_t event); /* 0x02f8f3f8 */
uint32_t af_machine0_request_result_b(uint32_t event); /* 0x02f8f938 */
int af_router_start_event(uint32_t event, uint32_t context); /* 0x02fa27c8 */
int af_router_event_ignored(uint32_t event); /* 0x02fa2840 */
int af_router_broadcast_event_idle(uint32_t event, uint32_t context); /* 0x02fa2860 */
int af_router_broadcast_event_machine27(uint32_t event, uint32_t context); /* 0x02fa2894 */
int af_router_broadcast_event_machine28(uint32_t event, uint32_t context); /* 0x02fa28c8 */
int af_router_restart_event(uint32_t event, uint32_t context); /* 0x02fa28fc */
int af_router_machine27_event(uint32_t event, uint32_t context); /* 0x02fa2970 */
int af_router_machine28_event(uint32_t event, uint32_t context); /* 0x02fa29e8 */
int af_ctl_start(uint32_t event, uint32_t context); /* 0x02fa70f0 */
int af_ctl_event_ignored(uint32_t event); /* 0x02fa72d8 */
int af_ctl_report_focused(uint32_t event, uint32_t context); /* 0x02fa72f8 */
int af_ctl_start_14c(void); /* 0x02fa7310 */
int af_ctl_start_14d(uint32_t event, uint32_t context); /* 0x02fa7338 */
int af_ctl_request_retarget(void); /* 0x02fa7378 */
int af_ctl_retarget_single_run(uint32_t event, uint32_t context); /* 0x02fa7390 */
int af_ctl_retarget_continuous(uint32_t event, uint32_t context); /* 0x02fa73e8 */
int af_ctl_retarget_record(uint32_t event, uint32_t context); /* 0x02fa7448 */
int af_ctl_retarget_settle(uint32_t event, uint32_t context); /* 0x02fa7498 */
int af_ctl_finish_on_frame_event(uint32_t event, uint32_t context); /* 0x02fa74e4 */
int af_ctl_post_area_setup_on_f6(void); /* 0x02fa758c */
int af_ctl_clear_area_setup_on_f8(void); /* 0x02fa75a4 */
int af_ctl_continuous_area_ready(uint32_t event, uint32_t context); /* 0x02fa75bc */
int af_ctl_continuous_switch_on(void); /* 0x02fa7624 */
int af_ctl_continuous_flag_on(void); /* 0x02fa7670 */
int af_ctl_arm_settle_on_82(void); /* 0x02fa76b8 */
int af_ctl_continuous_frame_ready(uint32_t event, uint32_t context); /* 0x02fa76d4 */
int af_ctl_finish_on_f9_await(uint32_t event, uint32_t context); /* 0x02fa7758 */
int af_ctl_continuous_record_done(uint32_t event, uint32_t context); /* 0x02fa7800 */
int af_ctl_finish_on_settle_await(uint32_t event, uint32_t context); /* 0x02fa78a0 */
int af_ctl_settle_elapsed(uint32_t event, uint32_t context); /* 0x02fa7948 */
int af_ctl_finish_on_e5_await(uint32_t event, uint32_t context); /* 0x02fa7abc */
int af_ctl_stage_record_on_e5(void); /* 0x02fa7b6c */
int af_ctl_mode5_stop(void); /* 0x02fa7bac */
int af_ctl_reset_flags_on_c9(void); /* 0x02fa7bf0 */
int af_ctl_report_failed_on_c9(uint32_t event, uint32_t context); /* 0x02fa7c08 */
int af_ctl_result_focused_on_c9(void); /* 0x02fa7c40 */
int af_ctl_stop_wait_on_c9(void); /* 0x02fa7c78 */
int af_ctl_mode5_exit_on_c9(void); /* 0x02fa7c94 */
int af_ctl_forward_event_idle(uint32_t event, uint32_t context); /* 0x02fa7cb4 */
int af_ctl_forward_event(uint32_t event, uint32_t context); /* 0x02fa7ccc */
int af_ctl_restart_after_hold(uint32_t event, uint32_t context); /* 0x02fa7ce4 */
int af_ctl_finish_on_58_await(uint32_t event, uint32_t context); /* 0x02fa7d84 */
int af_ctl_forward_event_settle(uint32_t event, uint32_t context); /* 0x02fa7e30 */
int af_ctl_start_armed_elapsed(uint32_t event, uint32_t context); /* 0x02fa7e4c */
int af_ctl_mode5_timer_elapsed(void); /* 0x02fa7f60 */
int af_ctl_stop_wait_elapsed(void); /* 0x02fa7f7c */
int af_ctl_notify_on_84(void); /* 0x02fa7f94 */
int af_ctl_report_14c_on_fc(uint32_t event, uint32_t context); /* 0x02fa7fac */
int af_ctl_mode5_wait_on_fc(uint32_t event, uint32_t context); /* 0x02fa7fd8 */
int af_ctl_result_focused_other(uint32_t event, uint32_t context); /* 0x02fa805c */
int af_ctl_mode5_run_other(uint32_t event, uint32_t context); /* 0x02fa813c */
int af_ctl_mode5_exit_other(uint32_t event, uint32_t context); /* 0x02fa8164 */
uint32_t af_movie_tick_waiting(void); /* 0x02fa96ac */
uint32_t af_movie_tick_measuring(void); /* 0x02fa96e0 */
uint32_t af_movie_measure_begin(void); /* 0x02fa97d4 */
void af_machine0_start_reset(void); /* 0x02faad58 */
void af_machine0_notify_clear(void); /* 0x02faadb4 */
void af_machine0_context_load(uint32_t handle, uint32_t event); /* 0x02faae5c */
void af_machine0_modules_start(uint32_t handle); /* 0x02fab004 */
uint32_t af_machine_slot_token_open(uint32_t slot, uint32_t kind, uint32_t event); /* 0x02fab3d4 */
void af_handle_slot_release(uint32_t slot); /* 0x02fab4a4 */
void af_handle_slot_log_held(uint32_t slot, uint32_t event); /* 0x02fab4ec */
void af_unit_setting_1058_clear(uint32_t context); /* 0x02fab544 */
uint16_t af_lens_state_bit1(void); /* 0x02fad240 */
uint16_t af_lens_state_bit2(void); /* 0x02fad2a0 */
void af_unit_kind8_descriptor_refresh(uint32_t context); /* 0x02fad724 */
void af_lens_target_state_publish(uint16_t target, int16_t converted, uint32_t stage_a, uint32_t stage_b); /* 0x02fae3e4 */
void af_publish_finish_result_record(uint32_t context); /* 0x02fae85c */
uint32_t af_lens_aux_word_1fa00(void); /* 0x02faed14 */
void af_lens_aux_flag_1fa10_set(uint32_t value); /* 0x02faed44 */
uint32_t af_lens_aux_flag_1fa10(void); /* 0x02faed50 */
void af_lens_state_latch(void); /* 0x02faedec */
int af_lens_state_ready_check(void); /* 0x02fafaa4 */
void af_default_block_copy(void *out); /* 0x02fafb00 */
_Bool af_retarget_class_enabled(int class_id); /* 0x02fb1988 */
void af_unit_scratch_block_clear(void); /* 0x02fb3594 */
uint32_t af_unit_tag_get(void); /* 0x02fb88e8 */
void af_context_aux_block_store(uint32_t context, uint32_t kind, const uint8_t *source); /* 0x02fbb0a4 */
void af_readout_config_snapshot_copy(void *dest, uint32_t *out_a, uint32_t *out_b, void *dest_c); /* 0x02fbb8d0 */
void af_readout_config_snapshot_store(const void *aux_copy, uint32_t word_364, uint32_t word_368, const void *block_370); /* 0x02fbb940 */
void af_ctl_aux_process(const void *message, uint8_t *out); /* 0x02fbb9a4 */
int32_t af_readout_position_offset_sum(int16_t position, int16_t offset); /* 0x02fbbdb4 */
void af_context_positions_publish(uint32_t context, const void *config_destination, uint8_t *readout, int16_t origin, const uint32_t *aux_list, uint32_t keep_position_12); /* 0x02fbbe3c */
void af_context_aux_refresh(uint32_t context, uint64_t pointer, int16_t signed_value); /* 0x02fbc4bc */
uint32_t af_frame_word_c10364(void); /* 0x02fbc738 */
void af_ctl_apply_config_pair(uint32_t context); /* 0x02fbc750 */
void af_ctl_aux_forward(const void *message, uint8_t *aux_block); /* 0x02fbc8ac */
void af_area_list_select_nearest(const struct AfAreaListInput *input, struct AfAreaListWork *work, struct AfAreaListOutput *out); /* 0x02fbd128 */
uint32_t af_ctl_range_selector(uint32_t value); /* 0x02fbd3bc */
void af_ctl_aux_block_callback(const void *message); /* 0x02fbd40c */
void af_area_list_from_recent_history(const struct AfAreaListInput *input, const struct AfAreaListWork *seed, struct AfAreaListOutput *out); /* 0x02fbd428 */
void af_area_list_window_filter(const struct AfAreaListInputHead *input, struct AfAreaListOutput *out); /* 0x02fbd888 */
void af_prepare_request_apply(const uint8_t *request); /* 0x02fbd998 */
uint8_t af_ctl_tracking_class(void); /* 0x02fbde9c */
void af_area_rect_relative_to_origin(uint64_t a, const uint32_t *area, uint32_t scale, const uint32_t *pair_words, uint64_t e, struct AfRelativeRect *out); /* 0x02fbe0ac */
void af_router_word_e90_store(uint32_t value); /* 0x02fbe14c */
uint32_t af_router_word_e90_load(void); /* 0x02fbe158 */
void af_ctl_store_flag_94(uint32_t value); /* 0x02fbe164 */
uint32_t af_router_clock_value_get(void); /* 0x02fbe170 */
void af_ctl_store_flag_98(uint32_t value); /* 0x02fbe17c */
uint32_t af_ctl_load_flag_98(void); /* 0x02fbe188 */
void af_ctl_store_flag_9c(uint32_t value); /* 0x02fbe194 */
void af_ctl_store_continuous_flag(uint32_t value); /* 0x02fbe1a0 */
uint32_t af_router_word_ea0_load(void); /* 0x02fbe1ac */
uint32_t af_router_word_ea8_load(void); /* 0x02fbe1d0 */
uint32_t af_router_word_f9c_load(void); /* 0x02fbe1dc */
uint32_t af_router_word_fa0_load(void); /* 0x02fbe1e8 */
uint8_t af_readout_combo_class(uint32_t context); /* 0x02fbe1f4 */
uint8_t af_frame_format_class(uint32_t context); /* 0x02fbe2f4 */
uint8_t af_context_frame_kind_code(uint64_t context); /* 0x02fbe3b8 */
_Bool af_router_idle(void); /* 0x02fbe3cc */
void af_readout_request_post_1568(void); /* 0x02fbe3f4 */
void af_lens_state_latch_if_ready(void); /* 0x02fbe418 */
int af_router_flag_88_is_set(void); /* 0x02fbe438 */
_Bool af_router_machine27_selected(void); /* 0x02fbe4a8 */
int af_router_mode5_check(void); /* 0x02fbe4fc */
int af_router_machine28_exit(void); /* 0x02fbe524 */
void af_ctl_refresh_aux_state(void); /* 0x02fbe56c */
uint32_t af_ctl_target_stable(uint16_t a, uint16_t b, uint32_t kind, uint32_t flag, int16_t range); /* 0x02fbe598 */
uint32_t af_mode_b_from_result_byte(uint8_t value); /* 0x02fbeb14 */
void af_area_list_from_mask(uint32_t context, struct AfAreaListOutput *out); /* 0x02fbeb28 */
void af_phase_published_select(struct AfPhasePublishSelectBlock *block); /* 0x02fbeb90 */
uint32_t af_unit_lens_precheck(uint32_t context); /* 0x02fbecf8 */
_Bool af_ctx_mode_word_supported(uint32_t context, uint32_t mode_word); /* 0x02fbee38 */
uint32_t af_start_block_reason(void); /* 0x02fbee94 */
void af_area_list_from_input_block(const struct AfAreaListInput *input, struct AfAreaListOutput *out); /* 0x02fbf37c */
void af_area_mask_build(uint32_t context, uint8_t *mask); /* 0x02fbf5e0 */
void af_area_extent_table_build(uint32_t frame, uint32_t sensor_mode, const uint8_t input[20], uint64_t arg4, uint8_t *out); /* 0x02fbf6ac */
int af_ctl_retarget_check(int flag, uint32_t context); /* 0x02fbf84c */
uint32_t af_ctl_timer_b7_gate_load(void); /* 0x02fbf8a8 */
_Bool af_ctl_frame_mode_allows(uint32_t mode_id, uint32_t context); /* 0x02fbf8b4 */
void af_router_staged_2944_clear(void); /* 0x02fbfbac */
uint32_t af_router_classify_request(uint32_t context); /* 0x02fbfbb8 */
void af_router_begin_session(uint32_t context); /* 0x02fbfc64 */
int af_result_area_list_allowed(void); /* 0x02fc03e4 */
void af_ctl_publish_context_frame(uint32_t context); /* 0x02fc0458 */
uint32_t af_ctl_begin_two_phase(void); /* 0x02fc04b0 */
uint32_t af_stream_grid_cell_index(const uint8_t *center, const void *dimensions, uint32_t index, uint32_t subject_kind); /* 0x02fc04d4 */
void af_stream_grid_dimensions(void *dimensions); /* 0x02fc0578 */
int32_t af_stream_queue_finish_callback(void); /* 0x02fc26f8 */
void af_stream_finish_notify(void); /* 0x02fc274c */
uint32_t af_word_04ae3ee4_get(void); /* 0x02fc2d50 */
uint32_t af_ctl_word_04ae3ee8_get(void); /* 0x02fc31a8 */
void af_machine_trace_unless_answer_2(int answer); /* 0x02fc367c */
void af_stream_finalize_request(void); /* 0x02fc38a4 */
_Bool af_source_mode_is_6(void); /* 0x02fc3eb4 */
uint16_t af_capture_scale_percent(const uint8_t *block); /* 0x02fc4ebc */
void af_start_limits_set(uint32_t value); /* 0x02fc4f48 */
uint32_t af_ctl_extra_phase_gate(uint32_t context, uint32_t source_mode, const uint8_t *snapshot); /* 0x02fc5108 */
void af_request_fill_exposure(struct AfLensWorkFrame *block); /* 0x02fc5198 */
_Bool af_ctl_sensor_mode_phase_allowed(void); /* 0x02fc53dc */
void af_request_fill_frame_queries(struct AfLensWorkFrame *block); /* 0x02fc5440 */
void af_request_fill_session_queries(uint8_t *block); /* 0x02fc55d8 */
void af_ctl_set_lens_target(void); /* 0x02fc57d4 */
void af_request_set_modes(struct AfPrepareRequest *request); /* 0x02fc5940 */
void af_request_fill_area_list(struct AfPrepareRequest *request); /* 0x02fc59cc */
uint32_t af_ctl_subject_phase_wanted(void); /* 0x02fc5c58 */
void af_ctl_record_complete(uint8_t *record); /* 0x02fc5d14 */
void af_move_done_post_lens_work_request(void); /* 0x02fc5d40 */
void af_move_callback_event_82(void); /* 0x02fc5d9c */
void af_move_callback_event_81(void); /* 0x02fc5dbc */
void af_ctl_callback_candidate(void); /* 0x02fc5ddc */
void af_ctl_callback_settle(void); /* 0x02fc5dfc */
void af_ctl_callback_alt_build(uint32_t result); /* 0x02fc5e1c */
void af_ctl_callback_lens_work(void); /* 0x02fc5e44 */
void af_ctl_callback_b7(void); /* 0x02fc5e64 */
void af_ctl_callback_b8(void); /* 0x02fc5e84 */
void af_move_request_done_event_84(void); /* 0x02fc5ea4 */
void af_area_setup_done_callback(void); /* 0x02fc5ec4 */
void af_stage_completion(void); /* 0x02fc5f1c */
void af_area_setup_prepare_frame(const struct AfAreaSetupInput *input); /* 0x02fc62e8 */
int af_ctl_mode_is_5(void); /* 0x02fc653c */
uint32_t af_ctl_active_get(void); /* 0x02fc6550 */
void af_phase_phase_words_collect(uint16_t *out, uint8_t count); /* 0x02fc655c */
void af_ctl_enter_mode_4(uint32_t context); /* 0x02fc65c0 */
void af_ctl_prepare_stage_a(void); /* 0x02fc65f8 */
void af_ctl_publish_lens_target(void); /* 0x02fc670c */
void af_ctl_set_mode4(void); /* 0x02fc6760 */
void af_stage_request_prepare(void); /* 0x02fc6770 */
void af_ctl_prepare_kind_default(uint32_t context, struct AfPrepareRequest *request); /* 0x02fc67ac */
void af_ctl_prepare_kind_8(uint32_t context, struct AfPrepareRequest *request); /* 0x02fc6844 */
void af_ctl_prepare_kind_3(uint32_t context, struct AfPrepareRequest *request); /* 0x02fc6900 */
void af_ctl_prepare_kind_2(struct AfPrepareRequest *request); /* 0x02fc697c */
void af_ctl_prepare_kind_5(uint32_t context, struct AfPrepareRequest *request); /* 0x02fc6a78 */
void af_ctl_finish_prepare(uint32_t context); /* 0x02fc6ad0 */
void af_ctl_clear_active(void); /* 0x02fc6e70 */
void af_start_notify(void); /* 0x02fc6e7c */
void af_active_flag_set(void); /* 0x02fc6ea4 */
void af_ctl_clear_area_setup_busy(void); /* 0x02fc6eb4 */
void af_ctl_clear_settle_armed(void); /* 0x02fc6ee8 */
void af_record_busy_clear(void); /* 0x02fc6ef4 */
void af_ctl_set_stop_request(void); /* 0x02fc6f00 */
void af_ctl_clear_stop_request(void); /* 0x02fc6f10 */
void af_ctl_set_lens_work_published(void); /* 0x02fc6f1c */
void af_ctl_mark_timer_b8_armed(void); /* 0x02fc6f34 */
void af_ctl_mark_timer_b7_armed(void); /* 0x02fc6f54 */
void af_ctl_clear_timer_b7_armed(void); /* 0x02fc6f74 */
uint32_t af_ctl_retarget_flag(void); /* 0x02fc6f8c */
void af_ctl_set_retarget_flag(void); /* 0x02fc6f98 */
void af_ctl_set_flag_ec(uint32_t value); /* 0x02fc6fb4 */
void af_ctl_publish_candidate(void); /* 0x02fc6fc0 */
void af_ctl_arm_settle_timer(void); /* 0x02fc70b4 */
void af_area_setup_post_a(void); /* 0x02fc70f0 */
void af_area_setup_post_b(void); /* 0x02fc71d4 */
void af_stage_record_header(void); /* 0x02fc736c */
void af_ctl_state5_special(void); /* 0x02fc77c8 */
void af_ctl_notify_flag(void); /* 0x02fc79c8 */
void af_ctl_publish_lens_work(void); /* 0x02fc79f8 */
void af_ctl_arm_timer_b7_or_b8(void); /* 0x02fc7b50 */
void af_ctl_cancel_timer(void); /* 0x02fc7bb0 */
void af_ctl_arm_timer_b8(void); /* 0x02fc7bc4 */
void af_ctl_post_move_request_cb(void); /* 0x02fc7bf4 */
void af_ctl_clear_word_9fc_and_complete_stage(void); /* 0x02fc7c10 */
void af_ctl_after_event_cleanup(uint32_t context); /* 0x02fc7c2c */
int af_ctl_settle_not_armed(void); /* 0x02fc7cd0 */
void af_ctl_post_move_hold_if_settle_armed(void); /* 0x02fc7ce4 */
int af_ctl_area_setup_idle(void); /* 0x02fc7d04 */
int af_ctl_grid_ready(void); /* 0x02fc7d18 */
int af_ctl_record_idle(void); /* 0x02fc7d4c */
int af_ctl_can_finalize(void); /* 0x02fc7d60 */
int af_ctl_mode_below_2(void); /* 0x02fc7dc4 */
int af_ctl_settle_wanted(void); /* 0x02fc7dd8 */
int af_ctl_result_code_is_6(void); /* 0x02fc7e24 */
uint32_t af_ctl_stop_request(void); /* 0x02fc7e38 */
int af_ctl_start_gate_a(void); /* 0x02fc7e44 */
int af_ctl_stop_ready(void); /* 0x02fc7ecc */
int af_ctl_flag_e90_get(void); /* 0x02fc7f08 */
uint32_t af_ctl_lens_work_published(void); /* 0x02fc7f1c */
uint32_t af_ctl_timer_b8_armed(void); /* 0x02fc7f30 */
uint32_t af_ctl_source_mode_for_context(uint32_t context); /* 0x02fc7f44 */
void af_ctl_begin_session(uint32_t context); /* 0x02fc7fb0 */
int af_ctl_continuous_get(void); /* 0x02fc863c */
void af_ctl_set_continuous_flag(uint32_t value); /* 0x02fc8650 */
int32_t af_ctl_lens_position_minus_offset(uint32_t context, uint32_t retarget); /* 0x02fc867c */
int af_ctl_a14_is_zero(void); /* 0x02fc8728 */
int af_ctl_start_variant(void); /* 0x02fc873c */
void af_ctl_record_snapshot(void); /* 0x02fc8790 */
void af_ctl_state7_result(void); /* 0x02fc89e4 */
void af_area_setup_post_c(void); /* 0x02fc8e50 */
int af_ctl_request_ready(uint32_t context); /* 0x02fc8ffc */
int af_ctl_start_gate_b(void); /* 0x02fc91b4 */
int af_ctl_a0d4_mode8(void); /* 0x02fc924c */
void af_phase_request_pack(void); /* 0x02fc9280 */
int af_ctl_two_phase_wanted(uint32_t context); /* 0x02fc9870 */
void af_phase_result_publish(uint32_t context, const uint8_t *frame, const uint8_t *config, const uint8_t *header); /* 0x02fc98c4 */
void af_phase_results_apply(void); /* 0x02fc99c4 */
int af_ctl_always_one(uint32_t context); /* 0x02fca6c4 */
_Bool af_drive_mode_gate(void); /* 0x02fca6cc */
void af_ctl_start_af(void); /* 0x02fca758 */
int32_t af_temperature_compensated_value(int16_t value); /* 0x02fcabec */
void af_capture_block_build(uint32_t flag, void *out); /* 0x02fcace0 */
void af_ctl_capture_start_context(void); /* 0x02fcae48 */
void af_ctl_prepare_stage_b(void); /* 0x02fcafb4 */
void af_ctl_load_from_source(void); /* 0x02fcb0ec */
void af_ctl_load_from_staging(void); /* 0x02fcb238 */
void af_exposure_save_context_terms(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4, uint32_t arg5); /* 0x02fcfa3c */
void af_exposure_snapshot_context_terms(void); /* 0x02fcfa74 */
void ae_ready_start_exposure_info(uint32_t context); /* 0x02fd0900 */
uint32_t ae_trace_exposure_callback_enabled(void); /* 0x02fe9438 */
uint32_t af_word_049afeac_load(void); /* 0x02fea240 */
void af_state_enter_apply(uint32_t state); /* 0x02feaf18 */
uint32_t af_context_pointers_mismatch(uint32_t handle); /* 0x02febc6c */
uint32_t ae_clear_auxiliary_debug_fields(void); /* 0x02fef6c4 */
void ae_publish_s1_exposure_terms(uint32_t lens_code, uint32_t lens_state, uint16_t window, uint16_t term, uint16_t half_sum, uint16_t sensor_term, uint16_t exposure, uint16_t zero_a, uint32_t offset, uint32_t selector, uint16_t half_164, uint16_t half_146, uint32_t adjustment_code, uint16_t adjustment_half, uint8_t adjustment_flag, uint32_t zero_b, uint32_t row, uint16_t original_term, uint32_t zero_c, uint32_t rate_limit, uint32_t aperture_mode, uint16_t half_144); /* 0x02fef6f4 */
void ae_publish_s1_exposure_trace(const uint8_t *trace); /* 0x02fefa54 */
uint32_t ae_select_exposure_lens_code(const struct af_alt_mode_select_input *sel_in, const struct af_alt_mode_fit_input *fit_in, int16_t term); /* 0x02fefba4 */
void ae_init_fixed_exposure_info(void); /* 0x02ff2f20 */
void ae_init_s1_exposure_info(void); /* 0x02ff3ae0 */
void ae_init_continue_exposure_info(void); /* 0x02ff52f0 */
void ae_init_caf_exposure_info(void); /* 0x02ff76ec */
uint32_t af_exposure_flags_update(void); /* 0x02ff93a4 */
void af_unit_flags_trace(void); /* 0x02ff9b4c */
void af_exposure_block_fill(struct af_unit_flags_block *out, uint32_t mode); /* 0x02ffdbd8 */
uint32_t af_lens_range_gate(void); /* 0x02fffac8 */
uint32_t af_subject_mode_word_is_0x3c(void); /* 0x02fffd7c */
void af_caf_peak_search_trace(void); /* 0x03000244 */
void af_caf_state_init(void); /* 0x03000430 */
uint32_t af_caf_peak_drive_verdict(void); /* 0x03000d54 */
uint32_t af_caf_focus_drive_verdict(void); /* 0x03000e5c */
uint32_t af_block_b_entry_scan(void); /* 0x03000f78 */
void caf_table20_walk(void); /* 0x03003af0 */
uint32_t caf_table20_step(void); /* 0x0300425c */
uint32_t af_caf_direction_judgment_verdict(void); /* 0x03006160 */
uint32_t af_caf_frame_verdict(uint32_t param_1); /* 0x030090f8 */
uint32_t af_caf_movie_jump_verdict(void); /* 0x0300a750 */
uint32_t af_caf_movie_peak_store_drive_verdict(void); /* 0x0300b4d8 */
uint32_t af_caf_movie_peak_store_flag_verdict(void); /* 0x0300b540 */
uint32_t af_focus_drive_time_limit(void); /* 0x0300bd18 */
void af_unit_close_clear_words(void); /* 0x0300c0c4 */
void af_move_request_post_15c6_build(void); /* 0x0300d984 */
uint32_t af_unit_word_1194_get(void); /* 0x0300e774 */
void af_frame_info_publish(uint32_t context); /* 0x0300e780 */
uint8_t *af_unit_state_block(void); /* 0x0300e9f8 */
void af_unit_event_wait_done(void); /* 0x0300ea58 */
void af_subjdc_done_event(void); /* 0x0300ea78 */
void af_subjdc_19e8_done_event(void); /* 0x0300ea94 */
void af_subject_done_event(void); /* 0x0300eb04 */
void af_subjdc_result_post_d7(const uint8_t *result); /* 0x0300eb44 */
void af_ctl_drive_complete_callback(void); /* 0x0300ecb8 */
void af_state_machine_trace(uint16_t machine_id, uint32_t raw_event); /* 0x0300ece0 */
void state_machine_trace_stub(void); /* 0x0300ed58 */
void af_unit_descriptor_value_set_and_post(uint32_t context, uint32_t value); /* 0x0300f174 */
int16_t af_focus_base_position_adjusted(uint32_t value, uint32_t a, uint32_t lens_mode); /* 0x0300f19c */
void af_wait_unit_event(void); /* 0x0300f584 */
int16_t af_lens_code_scaled_offset(int16_t target, uint32_t row, uint32_t code_from, uint32_t code_to, uint32_t unused_a, uint32_t unused_b, uint32_t lens_mode, uint32_t context); /* 0x0300f5c4 */
uint64_t af_requester_handle(uint32_t context); /* 0x0300f650 */
uint32_t af_ctl_context_flag(uint32_t context); /* 0x0300f77c */
void af_lens_work_callback_region_lookup(void); /* 0x0300f9d8 */
void af_ctx_descriptor_refresh(uint32_t context); /* 0x0300fa1c */
void af_ctx_frame_query(uint32_t context, uint32_t *kind, uint64_t *size, uint16_t *scale, uint32_t dimensions[2]); /* 0x0300fa4c */
_Bool af_ctx_active_mode_is_8(void); /* 0x0300fb80 */
void af_unit_close_platform_notify(uint32_t value, uint32_t context); /* 0x0300fbe0 */
int af_ctx_scaled_value_3a(uint32_t context); /* 0x0300fc20 */
_Bool af_area_descriptor_wanted(uint32_t context); /* 0x03010424 */
uint32_t af_subject_snapshot_build(uint32_t context, struct AfSubjectSnapshot *out); /* 0x030105e8 */
void af_area_descriptor_snapshot_fill(uint32_t context, uint8_t *descriptor); /* 0x030106c4 */
void af_area_descriptor_post_if_wanted(uint32_t context, const void *descriptor); /* 0x0301074c */
uint32_t af_lens_travel_check_thunk(uint32_t lens_state, uint32_t d0, uint32_t flag); /* 0x03010cf4 */
void af_subject_wanted_latch(uint32_t context); /* 0x030111f8 */
uint32_t af_subjdc_request_and_wait(uint32_t context); /* 0x03011304 */
uint32_t af_request_class_table_lookup(uint32_t a, uint32_t b, uint32_t variant, uint32_t context); /* 0x0301142c */
void af_ctx_match_history_entry(uint32_t context, uint8_t *header); /* 0x03011518 */
_Bool af_ctx_kind_config_flag(uint32_t context); /* 0x03011624 */
_Bool af_frame_global_flag_is_1(void); /* 0x03011d8c */
void af_subject_request_submit(uint32_t context, const void *request, uint32_t publish); /* 0x03011da8 */
void af_area_request_dispatch(uint32_t context, uint32_t mode); /* 0x03011e80 */
void af_subject_request_submit_default(uint32_t context, uint32_t arg); /* 0x03011fd0 */
void af_result_reason_frame_value_store(uint32_t context, const uint8_t *record); /* 0x030122b0 */
uint32_t af_frame_exposure_value(uint32_t context); /* 0x03012994 */
_Bool af_ctx_global_flag_when_ungated(uint32_t context); /* 0x03012c34 */
void af_subjsubhist_claim_owner_default(void); /* 0x03012d58 */
void af_context_descriptor_rebuild(uint32_t handle); /* 0x03012d74 */
uint32_t af_session_short_path_active(void); /* 0x03012e78 */
uint32_t af_region_record_fill_kind5(uint32_t context, uint8_t *record); /* 0x030130f8 */
void af_subject_detection_record_build(uint32_t context, uint64_t flags, uint32_t arg3, uint8_t *record); /* 0x030131b8 */
void af_region_pick_and_prepare(uint32_t context, uint64_t value, struct AfRegionSet *set); /* 0x03013224 */
uint32_t af_frame_flags_to_class(uint32_t context); /* 0x03013370 */
void af_subject_ai_wait(uint32_t handle); /* 0x030133e0 */
void af_drive_record_send(const void *record); /* 0x03013508 */
void af_ctl_notify_drive(void); /* 0x03013534 */
int af_drive_record_build(uint32_t profile, int16_t target, uint32_t drive_class); /* 0x03013550 */
void af_focus_error_report(uint32_t context, int16_t position_a, int16_t position_b, uint32_t step_arg_a, uint32_t step_arg_b); /* 0x030137f4 */
void af_alt_build_request_null_callback(void); /* 0x03013964 */
uint32_t af_extra_phase_enabled(uint32_t context, uint32_t option, const uint8_t *snapshot); /* 0x03013980 */
void af_subjdc_area_setup(uint32_t context, uint32_t value); /* 0x03013b58 */
uint32_t af_subjdc_request_start(uint32_t context); /* 0x03013c84 */
void af_result_subjdc_request_send(uint32_t context, const uint8_t *record); /* 0x03013ce8 */
void af_subjdc_area_setup_if_frame5(uint32_t handle); /* 0x03013d4c */
uint32_t af_subject_request_use_live(uint32_t context); /* 0x03013d94 */
void af_subject_request_get(uint32_t context, void *out); /* 0x03013e30 */
void af_subject_request_refresh(uint32_t context); /* 0x03013eb0 */
void af_capability_block_update(uint32_t context, const void *record, uint32_t mode_flag, uint32_t unused); /* 0x03013fe8 */
void af_capability_refresh_from_unit_pair(uint32_t context); /* 0x030142a8 */
void af_unit_callback_notify_kind2(void); /* 0x0301480c */
void af_subjsubhist_owner_callback(void); /* 0x03014a9c */
void af_descriptor_word_set_and_notify(uint32_t context, uint32_t value); /* 0x03014ec0 */
void af_record_reset(uint8_t *record); /* 0x03014f6c */
void af_record_table_reset(void); /* 0x03015038 */
void af_refresh_focus_debug_display(void); /* 0x03015b78 */
void af_adjustment_message_task(void); /* 0x03017708 */
void af_initialize_adjustment_message_task(void); /* 0x0301778c */
void af_marker_table_flag_set(void); /* 0x03017804 */
void af_event_post(uint16_t event, const void *payload, uint32_t size); /* 0x03017820 */
void af_calculation_message_task(void); /* 0x0301795c */
void af_initialize_calculation_message_task(void); /* 0x030179d4 */
void af_marker_table_noop_a(void); /* 0x03017a3c */
void af_mode_message_task(void); /* 0x03017e70 */
void af_initialize_mode_message_task(void); /* 0x03017ee8 */
void af_marker_table_noop_b(void); /* 0x03017f50 */
uint32_t sr_scene_is_refinable(uint32_t mode); /* 0x03017fa0 */
uint32_t sr_scene_from_family(uint8_t param_1); /* 0x03018020 */
uint64_t sr_scene_merge(uint32_t param_1, uint64_t param_2); /* 0x0301807c */
void af_region_shrink_by_ratio_curve(const uint8_t curve[4], uint32_t frame_dim, uint32_t *size, uint32_t *pos); /* 0x03018270 */
uint32_t normalize_class_1_to_5(uint32_t cls); /* 0x03018334 */
_Bool sr_scene_class_enabled(uint32_t param_1); /* 0x03018368 */
uint32_t sr_scene_refine(uint32_t param_1, uint32_t param_2, int32_t param_3); /* 0x03018498 */
int32_t sr_user_flag_a_apply(int32_t param_1); /* 0x03018990 */
uint8_t af_config_ramp_value(uint32_t threshold_key, uint32_t value_key, uint8_t input); /* 0x030189f0 */
uint8_t sr_remap_enabled(uint64_t param_1, int32_t param_2); /* 0x03018c64 */
uint32_t sr_user_flag_a(uint32_t arg0); /* 0x03018cb4 */
uint32_t sr_user_flag_b(uint32_t arg0); /* 0x03018ce4 */
void sr_set_stabilization_flag(uint32_t ctx, uint64_t unused_arg1, uint32_t mode, uint16_t *out_flags); /* 0x03019008 */
uint32_t af_limit_gate_value(uint32_t context, uint32_t mode); /* 0x03019314 */
uint32_t af_limit_gate_eleven_value(uint32_t context, uint32_t mode); /* 0x03019534 */
uint32_t af_limit_gate_alt_value(uint32_t context, uint32_t mode); /* 0x030197f4 */
int32_t sr_low_light_remap(uint64_t param_1, uint64_t param_2, int32_t param_3); /* 0x03019a28 */
int16_t af_focus_range_center_position(uint32_t a, uint32_t b); /* 0x03019a98 */
uint32_t sr_frame_scene_probe(uint32_t context, uint32_t selector); /* 0x0301a388 */
uint32_t af_ctx_index_term_profile_curve(uint32_t context, uint32_t arg); /* 0x0301a648 */
uint32_t af_ctx_index_term_gate_scale(uint32_t context); /* 0x0301a848 */
uint32_t af_ctx_table_variant_selected(uint32_t context); /* 0x0301a944 */
int32_t frame_aperture_x10(uint32_t frame_handle, int16_t raw); /* 0x0301a994 */
uint32_t af_capture_alt_mode_valid(uint32_t context); /* 0x0301aa80 */
void af_region_rescale_pair(const struct AfFrameMapping *mapping, struct AfRegionPair *pair); /* 0x0301ab44 */
void sr_history_push_record(void *record); /* 0x0301ac70 */
void sr_region_rescale_block(uint64_t *param_1); /* 0x0301acf8 */
void sr_history_push_frame_record(uint64_t param_1, uint64_t param_2); /* 0x0301adc8 */
void sr_history_push(uint64_t param_1, uint64_t param_2); /* 0x0301af9c */
void sr_history_vote(int32_t param_1, uint32_t *param_2, uint16_t *param_3); /* 0x0301b020 */
void s54_activate_channel_adjustment_callbacks(void); /* 0x0301b144 */
void af_marker_table_reset(void); /* 0x0301b168 */
uint32_t af_unit_size_select(uint32_t context, uint16_t *out); /* 0x0301b35c */
_Bool af_lens_travel_check(uint32_t lens_state, uint32_t target, int32_t flag); /* 0x0301b43c */
uint32_t af_lens_query_verdict(const void *query); /* 0x0301b714 */
int16_t lens_target_correction_thunk(uint32_t frame_aux, uint32_t aux_56, int32_t target, uint32_t lens_mode, uint32_t p4_0x50, uint32_t flag); /* 0x0301b728 */
uint32_t af_lens_unit_word_ready(uint32_t flag, uint32_t value, uint32_t unit_word); /* 0x0301b73c */
void af_area_clamp_center(uint32_t *rect, uint32_t *min_bound, uint32_t *max_bound, uint32_t *scale, uint8_t mode, uint32_t *center, uint32_t *out_pair, uint32_t *ok); /* 0x0301bdec */
_Bool af_drive_high_limit_at_most(uint32_t row, uint32_t state, uint32_t temp, int16_t threshold); /* 0x0301bf84 */
void af_exposure_input_run_fixed_limits(const uint8_t *input, uint8_t *output); /* 0x0301c2c0 */
uint32_t af_exposure_scale_arg_primary(uint32_t context); /* 0x0301c54c */
uint32_t af_exposure_scale_arg_secondary(uint32_t context); /* 0x0301c5d4 */
uint64_t af_region_setup_arg(uint32_t frame_handle); /* 0x0301c670 */
uint8_t af_size_class_for_value(uint16_t value); /* 0x0301c79c */
void sr_history_clear_votes(void); /* 0x0301c7fc */
void sr_history_reset_ring(void); /* 0x0301c85c */
void sr_history_clear_candidates(void); /* 0x0301c8cc */
void s54u_draw_scene_selection(uint32_t selection, uint16_t flags); /* 0x0301ca78 */
int16_t af_focus_range_base_position(uint32_t a, uint32_t b); /* 0x0301ced4 */
uint8_t af_focus_range_class(const uint16_t *lens, uint32_t a, uint32_t b); /* 0x0301d064 */
void af_readout_table_rebase(const uint16_t *source, int16_t origin); /* 0x0301d208 */
uint32_t af_ctx_mode_gate(uint32_t context); /* 0x0301d948 */
uint32_t af_ctx_range_net_offset(uint32_t context, uint32_t value); /* 0x0301d95c */
uint32_t af_ctx_table_index_base(uint32_t context, uint32_t a); /* 0x0301da7c */
uint32_t af_ctx_value_for_lens_row(uint32_t context, uint32_t row); /* 0x0301dbb4 */
uint32_t af_ctx_table_pointer(uint32_t context, uint32_t a); /* 0x0301dbec */
uint64_t af_ctx_cell_count_pair(uint32_t context); /* 0x0301e248 */
void af_ctx_info_block_fill(uint32_t context, uint8_t out[0x1c]); /* 0x0301e2bc */
void s54u_draw_rate_status(uint32_t rate, int32_t status, int32_t alternate); /* 0x0301e32c */
uint32_t frame_availability_gate(uint32_t frame); /* 0x0301e758 */
int af_lens_profile_select(int variant, int flag); /* 0x0301e7f4 */
uint8_t af_lens_word_class(void); /* 0x0301ea48 */
void af_area_to_scaled_rect(uint32_t mode, const uint8_t area[0x20], uint16_t scale, const void *pair, const uint32_t *unit_in, uint32_t out[4]); /* 0x0301ea94 */
void af_layout_build(uint32_t kind, const uint8_t area[0x20], uint16_t scale, const void *pair, const uint32_t *unit, struct AfLayoutRecord *out); /* 0x0301ec30 */
uint32_t af_frame_kind_is_even_class(uint32_t kind); /* 0x0301ed60 */
void af_lens_offset_pair_if_enabled(uint16_t *out_a, uint16_t *out_b); /* 0x0301ed88 */
uint8_t af_grid_pair_to_selector(const int32_t pair[2]); /* 0x0301edd0 */
void af_grid_selector_pair(uint32_t selector, uint32_t pair[2]); /* 0x0301ee50 */
_Bool af_unit_mode_check(uint32_t context, uint32_t mode_id, int32_t flag); /* 0x0301ef7c */
uint32_t af_unit_mode_check_no_flag(uint32_t context, uint32_t mode_id); /* 0x0301f0dc */
uint32_t af_capture_scale_clamped(uint32_t context, int16_t offset, uint32_t bc, int16_t c0); /* 0x0301f1d0 */
void af_grid_centered_bounds(const uint16_t *aspect, uint32_t low[2], uint32_t high[2]); /* 0x0301f204 */
int32_t af_position_to_grid_cell(uint32_t context, const uint32_t size[2], const uint16_t position[2], uint32_t cell[2]); /* 0x0301f270 */
void af_grid_cell_to_position(uint32_t mode, const uint32_t cell[2], const uint32_t reference[2], uint16_t out[2]); /* 0x0301f418 */
void af_area_rect_for_aspect(const uint16_t crop_aspect[2], const uint32_t input[2], uint32_t rect[4]); /* 0x0301f530 */
void af_frame_center(const void *input, const uint16_t point[2], const uint8_t *crop, uint32_t center[2]); /* 0x0301f628 */
void af_crop_point_to_area_point(const uint32_t *frame_size, const uint8_t *request, const uint32_t center[2], uint16_t out[2]); /* 0x0301f6e8 */
void af_context_area_rect(uint32_t handle, const uint32_t input[2], uint32_t rect[4]); /* 0x0301f7b4 */
void af_subject_center_to_rect(uint32_t context, const int32_t canvas[2], const uint16_t center[2], uint32_t out[4]); /* 0x0301f894 */
void af_frame_grid_counts(const struct AfFrameGridInput *in, struct AfGridLayout *layout); /* 0x0301f9bc */
void af_point_clamp_to_margin_rect(uint32_t context, uint32_t point[2]); /* 0x0301fd44 */
int32_t af_move_size_split(int16_t value, int16_t *out_a, int16_t *out_b, uint32_t p4, uint64_t p5, uint32_t p6); /* 0x0301fe0c */
int32_t af_move_extra_amount(uint32_t p2, uint32_t p3, uint32_t p4, uint32_t p5, uint32_t p6); /* 0x03020088 */
int32_t af_move_size_split_from_lens_key(int16_t value, uint32_t p2, uint32_t p3, uint32_t p4, uint32_t p5, uint32_t p6, int16_t *out_a, int16_t *out_b, uint32_t p9); /* 0x030200ac */
void af_grid_tuning_block(uint32_t table_index, uint32_t row, uint32_t code, uint8_t input, struct AfGridTuningBlock *out); /* 0x030203c0 */
void af_ctx_value_block_fill(uint32_t context, uint8_t out[8]); /* 0x030204b0 */
uint32_t af_frame_rate_code_to_milli_hz(uint32_t code); /* 0x03020590 */
uint32_t exposure_delay_other(int16_t value, uint32_t b9, uint32_t *out_a, uint32_t *out_b); /* 0x03020638 */
int32_t af_exposure_delay_b(int16_t value, uint32_t b9, uint32_t df, uint32_t ba); /* 0x0302065c */
int32_t af_exposure_class_b(int16_t value, uint32_t b9, uint32_t df, uint32_t ba); /* 0x030206e4 */
uint32_t exposure_query_by_readout_class(uint32_t a, uint32_t b, uint32_t c, uint32_t cls); /* 0x03020794 */
uint32_t frame_readout_class(uint32_t frame); /* 0x030207dc */
uint32_t frame_readout_class_is_3_or_4(uint32_t frame); /* 0x03020850 */
int32_t frame_period_readout_time_by_drive_class(uint32_t drive_class, void *record, uint32_t arg2, uint32_t arg3); /* 0x03020e90 */
int32_t frame_period_model(uint32_t drive_class, uint32_t readout_class, uint32_t period_us, uint32_t converted, uint32_t cal56, int16_t aperture_x10, uint32_t extra, uint32_t df, uint32_t q59e8); /* 0x03020ec4 */
uint8_t readout_config_byte(uint32_t frame, uint32_t mode); /* 0x03021228 */
uint32_t frame_readout_time_scaled(uint32_t frame, uint32_t mode, uint32_t extra); /* 0x03021274 */
uint32_t af_readout_class_3_override(uint32_t frame); /* 0x030212e4 */
_Bool frame_mode_gate_10c8(uint32_t frame); /* 0x030213d0 */
_Bool frame_sensor_mode_gate(uint32_t frame); /* 0x0302147c */
_Bool af_frame_assist_conditions_met(uint32_t frame); /* 0x03021560 */
uint8_t body_unit_variant_stage(void); /* 0x03021730 */
uint8_t exposure_stage_config_byte(int32_t mode); /* 0x03021748 */
void exposure_stage_pair(uint32_t a, uint32_t b); /* 0x030217cc */
void exposure_stage_flag(_Bool flag); /* 0x0302181c */
_Bool frame_sensor_mode_combo_supported(uint32_t frame); /* 0x03021864 */
_Bool frame_flag_df(uint32_t frame); /* 0x030218f4 */
int32_t frame_exposure_state_update(uint32_t frame, int16_t value, uint32_t b9); /* 0x03021ab4 */
uint32_t frame_readout_exposure_rounded(uint32_t frame, uint32_t extra); /* 0x03021b84 */
uint32_t frame_readout_total_ms(uint32_t frame); /* 0x03021ca8 */
uint32_t frame_timing_requirement(const struct frame_timing_request *req); /* 0x03021d14 */
uint32_t af_lens_code_limit(uint32_t lens, uint32_t code); /* 0x03023444 */
_Bool af_lens_position_over_limit(uint32_t context); /* 0x030234c0 */
void af_area_cell_minus_origin(uint32_t area_class, const uint32_t *area, const uint8_t flags[2], uint32_t cell[2]); /* 0x03023634 */
int32_t af_frame_rate_x10(uint32_t context); /* 0x030236c4 */
uint32_t af_frame_subject_mode_code_forward(uint32_t frame); /* 0x030236f8 */
uint32_t af_ctx_lens_ready_dispatch(uint32_t value); /* 0x0302370c */
uint32_t af_ctx_class_outside_3_to_6(uint32_t context); /* 0x03023740 */
_Bool af_frame_kind5_descriptor_state_is_2(uint32_t context); /* 0x03023760 */
_Bool af_unit_descriptor_not_single(uint32_t context); /* 0x030237a8 */
void af_stream_grid_cell_to_point(uint32_t cell, const uint8_t *center, const void *origin, void *point); /* 0x030237f0 */
uint32_t af_aux_rate_snap(uint32_t a, uint32_t b); /* 0x03023880 */
void af_capture_timing_pick_candidate(uint32_t mode, uint32_t row, int16_t value, uint32_t scale_flag, uint32_t aux, uint32_t *chosen, uint32_t *readout_time); /* 0x03023900 */
uint32_t af_frame_rate_slot_store(uint32_t rate); /* 0x03023b7c */
void af_record_scaled_rects(const uint8_t *rec, const uint32_t *items, const uint32_t *mode_block, uint32_t *out); /* 0x03023bc4 */
void af_region_resize_rect(const uint32_t frame_base[8], const struct AfRegionRecord *record, const uint32_t *frame, const struct AfRectLimits *limits, int32_t out[4]); /* 0x03023df8 */
int af_region_size_ok(const struct AfRegionRecord *record); /* 0x03023f14 */
uint64_t af_region_pick(uint32_t setup_arg, int prefer_alt, struct AfRegionSet *out); /* 0x03023ff0 */
int16_t af_move_value_select(int16_t a, uint32_t b, int16_t c); /* 0x03024578 */
uint32_t af_request_value_841c(uint32_t context, uint32_t context_flag); /* 0x03024594 */
void af_region_block_layout(const struct AfRegionSet *set, const struct AfRegionRequest *request, int unused_param, int limit_mode, struct AfRegionLayout *out); /* 0x030245d8 */
uint32_t af_region_primary_rect_get(uint64_t setup_arg, const struct AfRegionRequest *request, uint32_t mode_arg, uint8_t *valid, uint8_t out[32]); /* 0x03024a80 */
uint32_t af_region_frame_block_build(uint64_t setup_arg, const struct AfRegionRequest *request, uint32_t target_mode, uint32_t layout_arg, struct AfRegionFrameBlock *block); /* 0x03024b68 */
void af_area_boxes_grow_and_clamp(uint32_t aspect_pair, uint8_t *block); /* 0x03024df0 */
void sr_detect_raw_scene(uint32_t context, uint32_t selector, uint32_t *scene, uint16_t *flags); /* 0x0302503c */
void scene_recognition_select(uint32_t context, uint32_t selector, uint32_t *mode_a, uint16_t *mode_b); /* 0x030255cc */
void af_lens_move_params_select(uint32_t context, const uint8_t *snapshot, uint32_t mode, uint8_t *out); /* 0x030274e8 */
int32_t af_region_winner_for_context(uint32_t context); /* 0x03027624 */
uint32_t af_ctx_region_winner_is_3(uint32_t context); /* 0x03027644 */
_Bool af_ctl_capability(uint32_t context); /* 0x030277c4 */
void af_capture_alt_mode_resolve(const struct af_alt_mode_request *request, struct af_alt_mode_result *out); /* 0x03027910 */
uint32_t af_value_in_5_to_8(uint32_t value); /* 0x03027d94 */
void af_readout_table_shift(int16_t *table, uint16_t count, int16_t delta, int16_t maximum); /* 0x03028050 */
void af_nearest_grid_cell(const uint32_t *area, const uint32_t rect[4], uint32_t out[2]); /* 0x03029fa4 */
uint32_t af_config_times_count(uint32_t param_1, int16_t param_2, uint32_t param_3, uint32_t key_base); /* 0x0302b370 */
void af_work_job_geometry_fill(uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d, uint32_t m1, uint32_t m2); /* 0x0302bb50 */
uint32_t af_drive_request_value_1110_forward(uint32_t a, uint32_t b, uint16_t c); /* 0x0302bdac */
uint8_t af_drive_speed_config_select(uint32_t mode_a, uint16_t mode_b, uint32_t c, uint32_t d); /* 0x0302bdc0 */
uint32_t af_work_block_mode_code(void); /* 0x0302c474 */
_Bool af_frame_feature_gated_check(int32_t enabled, uint64_t a, uint8_t kind, uint32_t b, uint32_t c, uint32_t d); /* 0x0302ca18 */
uint32_t af_drive_request_value_1120_forward(uint16_t value, uint8_t *out_class); /* 0x0302ca58 */
int16_t af_drive_range_value_clamped(uint32_t context, uint8_t row); /* 0x0302ca6c */
uint32_t frame_subject_mode_code(uint32_t frame_handle); /* 0x0302cb90 */
uint32_t af_debug_log_enabled(void); /* 0x0302cbf4 */
void af_exposure_condition_log_print(const char *format, uint8_t area, int16_t h00, int16_t h12, uint32_t w04, uint32_t w0c, int16_t h14, int16_t h1a, int16_t h20, int16_t h10, int16_t h1e, uint32_t wb4, uint32_t wa8_or_4, uint32_t wd4, int16_t h44, uint32_t flag, const void *entry_a, const void *entry_b); /* 0x0302cc10 */
void af_area_exposure_condition_log(uint32_t context, const void *entry, uint32_t area); /* 0x0302d1f0 */
void ae_trace_exposure_display(uint16_t param_1, uint32_t param_2, int16_t param_3, uint16_t param_4, uint32_t param_5, uint32_t param_6); /* 0x0302d34c */
void af_debug_log_flag(const char *label, uint32_t value); /* 0x0302d5c4 */
void af_work_block_state_log(const uint8_t *block); /* 0x0302d67c */
_Bool af_readout_mode_is_0_1_or_4(uint32_t mode); /* 0x0302d728 */
_Bool af_readout_mode_is_3_or_5(int32_t mode); /* 0x0302d764 */
_Bool af_work_block_stage_pending(const uint8_t *block); /* 0x0302d850 */
void af_slot_record_post(uint8_t slot, uint8_t *table, uint16_t *param_3, int64_t param_4, int32_t param_5, uint32_t *source_a, int64_t source_b, uint64_t owner); /* 0x0302d908 */
void af_phase_message_post_1567(const void *block_a, const void *block_b, void (*callback)(void)); /* 0x0302d994 */
void af_work_block_frame_job_fill_forward(uint64_t a, uint64_t b, uint64_t c, uint32_t d, int32_t e, uint32_t f, uint64_t g, uint64_t h, void *i, uint32_t j, uint32_t k, uint16_t l, uint16_t m, void *n); /* 0x0302d9e4 */
uint32_t af_lens_block_position(uint32_t handle, uint32_t row, uint16_t *position); /* 0x0302dbfc */
uint32_t af_unit_mode_lookup_word(uint32_t context, int32_t flag); /* 0x0302dd78 */
void af_work_block_submit_if_eligible(uint8_t *block); /* 0x0302dda4 */
void af_debug_trace_clear(uint8_t *destination, int32_t flag); /* 0x0302deec */
void af_debug_trace_ring_copy(uint8_t *destination, uint32_t value, uint32_t one); /* 0x0302e05c */
void af_debug_trace_fill(uint8_t *destination, const uint8_t *source, int32_t readout_word_368, uint8_t entry_count, uint32_t value); /* 0x0302e2c4 */
void af_work_block_state_publish(const void *block); /* 0x0302e9e8 */
void af_drive_request_record_build_forward(uint32_t context, int32_t a, int32_t b, int32_t c, uint32_t d, uint32_t e, uint32_t f, void *g, void *h, void *i, uint32_t j, void *k, void *l, void *m); /* 0x0302ea94 */
void copy_frame_record_into_slot0(const void *record); /* 0x0302eb04 */
void af_area_exposure_condition_publish(uint32_t context); /* 0x0302ec9c */
uint32_t af_ctx_mode_a_gated(uint32_t context, int32_t gate); /* 0x0302f168 */
uint16_t af_ctx_mode_b_gated(uint32_t context, int32_t gate); /* 0x0302f1ac */
uint32_t af_drive_ctx_zero_term(uint32_t context, uint32_t flag); /* 0x0302f1f4 */
void af_drive_lens_position_init(struct AfDriveLensPosition *out, uint32_t value, int16_t position, uint32_t *scratch, uint32_t from_temperature); /* 0x0302f8dc */
void af_readout_request_send(uint8_t *readout_block, void (*callback)(const void *message)); /* 0x0302f9e4 */
uint32_t af_ctx_word_120_class_forward(uint32_t word_120); /* 0x0302fa58 */
uint32_t af_drive_subject_mode_for_flag(uint32_t context, uint32_t flag); /* 0x0302fbe4 */
void byte_0460c3c8_store(uint8_t value); /* 0x0302fc48 */
int16_t af_area_slot_index_lookup(uint32_t context, uint32_t slot); /* 0x0302fc60 */
void af_area_index_list_build(uint32_t context, uint32_t is_kind_5, struct AfAreaIndexList *out); /* 0x0302fcd4 */
uint32_t af_drive_word_1ac_unless_flagged(uint32_t context, uint8_t value); /* 0x0302ff54 */
uint32_t af_drive_lens_word_if_cfg(uint32_t context); /* 0x0302ffa0 */
uint32_t af_lens_state_for_index(uint32_t index, uint32_t extra, uint32_t c); /* 0x03030010 */
uint32_t af_unit_mode_gate_not_2f_38(uint32_t unit, uint32_t mode, int16_t half_98); /* 0x03030454 */
uint32_t af_drive_unit_mode_select(uint32_t context, uint32_t flag); /* 0x03030480 */
uint32_t af_readout_state_outside_8_9(uint32_t state); /* 0x03030cc0 */
uint32_t af_context_descriptor_pair_ready(uint32_t context); /* 0x03030d1c */
uint32_t af_drive_position_path_enabled(uint32_t context); /* 0x03030d70 */
uint32_t af_drive_lens_pair_resolve(uint32_t context, uint32_t value); /* 0x03030e78 */
_Bool af_drive_row_ready(uint32_t context, const void *record); /* 0x03030ff4 */
uint32_t af_drive_row_resolve(uint32_t context, uint32_t row, const uint8_t *record); /* 0x03031080 */
void af_focus_offset_and_table_pair(int16_t *out_a, int16_t *out_b); /* 0x03032efc */
void af_temperature_floor_clamp(int32_t one, int16_t *value); /* 0x030370c0 */
int16_t af_readout_position_reference(const uint8_t *block); /* 0x030395b4 */
void af_readout_outlier_limits(int16_t shift, uint16_t *out_a, uint16_t *out_b); /* 0x03039658 */
void af_record_config_init(const uint8_t *source, uint8_t *record); /* 0x03039764 */
void af_work_block_frame_job_fill(const uint32_t size_a[2], uint64_t buffer, const uint32_t size_b[2], int16_t offset, int16_t mode_code, uint8_t flag, uint64_t value_a, uint64_t value_b, const void *six_bytes, uint32_t aux, int32_t rate_enable, uint16_t p12, uint16_t p13, uint8_t *work_block); /* 0x0303a7a0 */
void af_work_block_trace_fill(const uint8_t *work); /* 0x0303ad60 */
uint32_t af_ctx_word_120_class(uint32_t word_120); /* 0x0303d910 */
void af_readout_job_build(struct AfReadoutJob *job, struct AfReadoutBuffers *buffers, uint64_t state_ptr, uint32_t context, const struct AfReadoutLensPosition *lens, int16_t shift_limit_base, uint32_t lens_row, uint32_t word_1c, uint32_t word_58, uint32_t flag_any_bit, uint32_t flag_bit0, const uint8_t *request_copy, uint32_t unused_word, uint32_t gate, uint32_t pair_2a0_low, uint32_t word_2a8, const uint8_t *area_270, const struct AfReadoutArea120c *area_120c, uint32_t word_1228, const uint8_t *tail_source); /* 0x0303d92c */
void af_readout_block_prepare(uint8_t *block); /* 0x0303e328 */
void af_drive_request_record_build(uint32_t context, int32_t a, int32_t b, int32_t c, uint32_t d, uint32_t e, uint32_t f, void *g, void *h, void *i, uint32_t j, void *k, void *l, void *m); /* 0x0303f458 */
void af_drive_request_record_build_shifted(uint8_t *m, int16_t wide_shift, int16_t narrow_shift, uint32_t row, int16_t row_offset_arg, uint16_t word_11b0, const uint8_t *request, uint32_t flag); /* 0x0303faa0 */
uint32_t af_drive_request_config_key(uint32_t a, uint32_t b, uint32_t flags); /* 0x030413a8 */
_Bool af_mode_in_set_2e_2f_36_38(uint32_t mode); /* 0x03042020 */
int32_t af_lens_code_position(uint64_t param_1, int32_t param_2, int32_t param_3); /* 0x030431ac */
int16_t af_alt_mode_window_ceiling(const struct af_alt_mode_select_output *record); /* 0x03046c3c */
int32_t af_alt_mode_exposure_cap(uint16_t half, uint32_t mode, int16_t term); /* 0x03046cac */
uint32_t af_mode_table_column_1(uint32_t index); /* 0x0304948c */
int32_t af_mode_table_column_0(uint32_t index); /* 0x030494a8 */
uint32_t af_mode_table_column_2(uint32_t index); /* 0x030494c4 */
void af_alt_mode_table_select(const struct af_alt_mode_select_input *in, struct af_alt_mode_select_output *out); /* 0x030494e0 */
uint32_t af_alt_mode_lens_code_upper(uint32_t mode, uint32_t row, uint32_t word, uint8_t flag); /* 0x030498d8 */
uint32_t af_alt_mode_lens_code(uint32_t mode, uint32_t row, uint64_t word, uint8_t flag); /* 0x03049a84 */
void af_alt_mode_lens_code_range(uint32_t mode, uint32_t row, uint32_t word, uint8_t flag, uint32_t *lo, uint32_t *hi); /* 0x03049c30 */
uint32_t af_alt_mode_lens_code_match(const uint8_t *record, const uint8_t *input, uint32_t key); /* 0x03049c94 */
uint32_t af_frame_mode_class_24(uint32_t mode); /* 0x03049ea4 */
uint32_t af_alt_mode_table_word_20(uint32_t mode); /* 0x03049ec0 */
int32_t af_frame_mode_flag_28(uint32_t mode); /* 0x03049edc */
uint32_t af_alt_mode_table_word_30(uint32_t mode); /* 0x03049f14 */
uint32_t af_alt_mode_table_word_2c(uint32_t mode); /* 0x03049f4c */
uint32_t af_frame_mode_kind_40(uint32_t mode); /* 0x03049f68 */
uint32_t af_frame_mode_index_44(uint32_t mode); /* 0x03049fa0 */
uint32_t af_frame_mode_value_via_44(uint32_t mode); /* 0x03049fbc */
uint32_t af_mode_prgln_pattern_lookup(uint32_t mode); /* 0x03049fe4 */
int32_t af_alt_mode_extra_offset(uint32_t mode); /* 0x0304a04c */
void af_alt_mode_window_clamp(int16_t half, const struct af_alt_mode_fit_input *record, uint32_t lens_code, uint32_t value, uint32_t row, uint16_t sensor_term, int16_t *out2, int16_t *out4, int16_t *p_exposure); /* 0x0304a108 */
uint32_t af_config_row_by_mode(uint32_t mode); /* 0x0304a2e8 */
uint32_t af_mode_turn_tv_pattern_lookup(uint32_t mode); /* 0x0304a34c */
uint32_t af_alt_mode_refine_enabled(uint32_t mode, int32_t a, int32_t b); /* 0x0304a3b0 */
struct af_mode_step_limit_keys af_mode_step_limit_keys(uint32_t mode); /* 0x0304a484 */
uint64_t af_mode_tier_row_word(uint32_t context, uint32_t tier); /* 0x0304a4ac */
struct af_tier_drive_pair af_mode_tier_drive_pair(uint32_t mode, uint32_t tier); /* 0x0304a4e4 */
uint16_t af_mode_tier_select(uint32_t mode_index, int16_t p2, uint32_t p3, uint32_t p4, uint32_t p5); /* 0x0304a76c */
int16_t af_alt_mode_window_tier_floor(int16_t window, uint8_t tier, const struct af_alt_mode_select_output *record); /* 0x0304a858 */
uint8_t af_alt_mode_window_tier_select(int16_t window, uint8_t count, const struct af_alt_mode_select_output *record); /* 0x0304a8c8 */
void af_alt_mode_window_solve(const struct af_alt_mode_fit_input *record, int16_t window, uint32_t a, uint32_t lens_state, uint32_t b, uint32_t one, int16_t span, uint32_t zero, uint64_t row, uint32_t word, uint32_t four, uint32_t flag, int16_t *out2, int16_t *out4, int16_t *out6, uint8_t *p_flag, int16_t *p_exposure); /* 0x0304a968 */
uint32_t af_frame_config_tier_key(uint32_t context, uint8_t limit); /* 0x0304aa5c */
int16_t af_frame_mode_config_value_x10(uint32_t size_x, uint16_t value); /* 0x0304aae8 */
_Bool af_alt_mode_gate_2f_38_half(int32_t lens_check, int32_t mode, int16_t half_90); /* 0x0304abb4 */
uint8_t af_alt_mode_flag_byte(int32_t lens_check, int32_t has_frame, uint32_t mode, int32_t value_a, int32_t class_b, int32_t one, int32_t unit_word); /* 0x0304ac0c */
int32_t af_alt_mode_lens_range_span(const struct af_alt_mode_select_output *record, uint32_t lens_code, uint32_t lens_state, uint32_t b, uint32_t unused_one, uint32_t row, uint32_t word, uint32_t flag); /* 0x0304ad50 */
int32_t af_alt_mode_window_upper_bound(const struct af_alt_mode_fit_input *record, uint32_t lens_code, uint32_t value, uint32_t lens_state, uint32_t b, uint32_t one, int16_t out2, uint32_t four, uint8_t flag, uint32_t row, int16_t sensor_term); /* 0x0304afd0 */
void af_mode_code_lookup(uint32_t p1, uint32_t p2, uint32_t p3, uint32_t p4, uint16_t idx, uint32_t k, uint32_t p7, uint32_t p8, uint32_t s0, uint8_t s1, uint32_t s2, uint32_t unused_18, uint32_t s4, uint32_t s5, uint32_t *out); /* 0x0304b250 */
int16_t af_alt_mode_rate_stops_hundredths(const struct af_alt_mode_select_output *record); /* 0x0304b400 */
int32_t af_alt_mode_window_lower_limit(const struct af_alt_mode_fit_input *record, uint32_t row, uint32_t word, uint8_t four, uint8_t flag, uint32_t lens_state, uint32_t one); /* 0x0304b528 */
void af_alt_mode_window_range_fit(const struct af_alt_mode_select_output *record, int16_t sum, uint32_t code, uint32_t lens_state, uint32_t word_b, uint32_t one, int16_t span, uint32_t row, uint32_t word, uint8_t tier_count, int16_t *out2, int16_t *out4, int16_t *out6, uint8_t *p_flag, int16_t *p_exposure); /* 0x0304be74 */
void af_alt_mode_window_fit_kind_2e(struct af_alt_mode_fit_input *record, const struct af_alt_mode_lens_ref *lens); /* 0x0304c2ac */
void af_alt_mode_window_fit_other_kind(struct af_alt_mode_fit_input *record, const struct af_alt_mode_lens_ref *lens); /* 0x0304c57c */
void af_alt_mode_window_fit_simple(struct af_alt_mode_fit_input *record, const struct af_alt_mode_lens_ref *lens); /* 0x0304c854 */
int32_t af_alt_mode_range_correction(int32_t param_1, int32_t param_2, uint32_t param_3, uint32_t param_4, int32_t param_5, uint32_t param_6, uint32_t param_7); /* 0x0304c898 */
int32_t af_range_term_select(uint32_t lens_check, uint32_t half_98_is_zero, uint32_t value, uint32_t temperature, uint32_t term_b32); /* 0x0304c930 */
void ae_trace_record_exposure(uint8_t param_1, uint32_t param_2, int16_t param_3, uint32_t param_4, int16_t param_5, uint32_t param_6, uint32_t param_7, uint32_t param_8, uint32_t param_9, int16_t param_10, int16_t param_11, int16_t param_12, int16_t param_13, uint32_t param_14, uint32_t param_15, int32_t param_16, int32_t param_17, uint32_t param_18); /* 0x0304cdd4 */
int32_t af_mode_step_limit_span(uint32_t mode); /* 0x0304e854 */
void af_alt_mode_window_edge_terms(const struct af_alt_mode_select_output *record, uint32_t code, uint32_t lens_code, uint32_t lower_code, uint32_t upper_code, uint32_t lens_state, uint32_t adjacent_state, uint32_t row, int16_t *out_lower, int16_t *out_upper); /* 0x0304e8c0 */
uint32_t af_alt_mode_threshold_code(uint32_t mode, uint32_t row); /* 0x0304ea28 */
void af_alt_mode_window_edge_steps(const struct af_alt_mode_select_output *record, uint32_t code, uint32_t lens_code, uint32_t lo, uint32_t hi, uint32_t lens_state, uint32_t word_b, uint32_t row, int16_t *out_a, int16_t *out_b); /* 0x0304ea74 */
void af_alt_mode_window_edge_apply(const struct af_alt_mode_select_output *record, uint32_t code, uint32_t lens_code, uint32_t lo, uint32_t hi, uint32_t lens_state, uint32_t word_b, uint32_t unused_arg7, uint32_t row, uint32_t unused_arg9, uint32_t skip_flag, uint8_t tier, int16_t *window); /* 0x0304eda4 */
void af_alt_mode_window_edge_clamp(const struct af_alt_mode_select_output *record, uint32_t code, uint32_t lens_code, uint32_t lo, uint32_t hi, uint32_t lens_state, uint32_t word_b, uint32_t unused_arg7, uint32_t row, uint32_t unused_arg9, uint32_t hold_flag, uint32_t side, uint8_t tier, int16_t *window); /* 0x0304ee58 */
int32_t af_alt_mode_tier_refine_step(const struct af_alt_mode_select_output *record, uint16_t half, uint32_t code, uint32_t lens_state, uint32_t word_b, uint32_t unused_one, uint16_t unused_span, uint32_t row, int16_t out6, uint8_t tier, uint32_t word, uint8_t flag, uint16_t sensor_term, uint8_t *p_flag, int16_t *p_out2, int16_t *p_out4, int16_t *p_exposure); /* 0x0304f2b8 */
int32_t af_alt_mode_tier_refine_loop(const struct af_alt_mode_select_output *record, uint16_t half, uint32_t a, uint32_t lens_state, uint32_t b, uint32_t one, uint16_t span, uint32_t row, int16_t out6, uint32_t word, uint8_t flag, uint16_t sensor_term, uint8_t *p_flag, int16_t *out2, int16_t *out4, int16_t *p_exposure); /* 0x0304f514 */
void af_alt_mode_window_fit(struct af_alt_mode_fit_input *c, const struct af_alt_mode_lens_ref *aux); /* 0x0304fdc8 */
void af_alt_mode_window_edge_store(const struct af_alt_mode_select_output *record, uint32_t code, uint32_t lens_code, uint32_t lo, uint32_t hi, uint32_t lens_state, uint32_t word_b, uint32_t span_arg7, int16_t bias, uint32_t row, uint32_t span_word, uint8_t span_flag, int16_t *upper_out, int16_t *lower_out); /* 0x03050b40 */
void af_config_pair_by_mode(uint32_t mode, uint32_t out[2]); /* 0x03058824 */
uint8_t af_config_byte_by_mode(uint32_t mode, uint32_t index); /* 0x03058894 */
void af_alt_mode_area_clamp(uint64_t row_word, uint32_t mode, uint8_t tier, uint16_t *a, int16_t *b); /* 0x030588d4 */
void af_timing_block_fill(void); /* 0x03059214 */
uint8_t *af_timing_words_block_address(void); /* 0x0305a068 */
int32_t frame_rate_x10(uint32_t frame); /* 0x0305a994 */
void af_layout5_select_none(struct AfLayout5Record *selection); /* 0x0305d854 */
void af_phase_layout5_classify(const struct AfLayout5Input *input, int32_t out[2]); /* 0x03062040 */
int32_t af_target_cluster_average(const struct AfClusterInput *in, struct AfClusterOutput *out); /* 0x030678ac */
uint32_t af_result_drift_exceeds(void); /* 0x03069ac4 */
uint32_t af_lens_query_verdict_eval(const struct AfLensQuery *q); /* 0x0306f5b4 */
uint32_t af_ctx_mode_gate_body(uint32_t context); /* 0x03070174 */
int32_t lens_target_correction(uint32_t frame_aux, uint32_t aux_56, int16_t target, uint32_t lens_mode, uint32_t p4_0x50, int32_t flag); /* 0x03071db4 */
void af_lens_code_cap_read(uint32_t *first, uint32_t *cap); /* 0x03071f58 */
uint32_t af_lens_unit_word_ready_check(uint32_t flag, uint32_t value, uint32_t unit_word); /* 0x03071fa4 */
uint32_t af_lens_cfg_bit_enabled(uint32_t kind); /* 0x0307200c */
uint32_t af_capture_scale_clamped_body(uint32_t context, int16_t offset, uint32_t bc, int16_t c0); /* 0x0307aafc */
int16_t af_config_temperature_offset(void); /* 0x0307ce4c */
uint32_t af_config_57d9_kind_index(void); /* 0x0307ce88 */
uint32_t af_config_62c2_scaled(uint32_t multiplier); /* 0x0307ceb4 */
_Bool af_drive_flag_table_test(int32_t side, int32_t c, uint32_t d, int32_t e, int32_t f, int32_t g, int32_t h); /* 0x0307cf68 */
uint32_t af_drive_flag_table_bit0(uint32_t a, uint8_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f, uint32_t g, uint32_t h); /* 0x0307d02c */
uint32_t af_drive_flag_table_test_gated(int32_t a, uint8_t b, int32_t c, uint32_t d, int32_t e, int32_t f, int32_t g, int32_t h); /* 0x0307d078 */
uint32_t af_drive_flag_table_any_bit(uint32_t a, uint8_t b, uint32_t c, uint32_t d, uint32_t e, uint32_t f, uint32_t g, uint32_t h); /* 0x0307d0c4 */
uint32_t af_unit_state_from_area_block(uint32_t a, uint32_t b); /* 0x0307d24c */
int32_t af_ctx_half_98_or_default_offset(uint32_t context); /* 0x0307d27c */
uint32_t af_rate_index_to_step(uint8_t index, uint32_t fallback); /* 0x0307d46c */
uint32_t af_drive_lens_state_get(void); /* 0x0307da50 */
uint32_t af_ctx_mode_or_scene_id(uint32_t context); /* 0x0307da94 */
void af_exposure_adjustment_code_set(uint32_t value); /* 0x0307e2ac */
const uint8_t *af_drive_log_timing_block(void); /* 0x0307e2b8 */
uint32_t af_ctx_offset_or_default_5(uint32_t context); /* 0x0307e2cc */
int af_exposure_context_flag(void); /* 0x0307e308 */
void af_debug_trace_ae_lock_change(uint32_t value); /* 0x0307e31c */
uint32_t af_config_bin_select(uint32_t use_alt_key); /* 0x0307e934 */
uint32_t af_rate_limit_config_byte(uint32_t index, int32_t sensor_mode); /* 0x03080b18 */
uint32_t global_word_04635878_get(void); /* 0x03080b48 */
void global_word_04635878_set(uint32_t value); /* 0x03080b54 */
uint32_t af_frame_rate_percent(int16_t p12, int16_t p13, uint32_t a, uint32_t b, uint32_t c, uint32_t d); /* 0x03080b60 */
uint32_t af_ctx_range_offset_term(uint32_t context); /* 0x030810b4 */
int32_t af_frame_rate_class_unit_b70(uint32_t context); /* 0x030813b8 */
uint32_t af_ctx_mode_window_probe(uint32_t context, uint32_t flag, uint32_t *out); /* 0x03081430 */
uint8_t af_frame_kind_rate_flag(int32_t frame_kind); /* 0x03081508 */
_Bool af_alt_mode_config_gate(int32_t lens_check, int16_t half, int32_t mode, uint32_t ratio_arg, int32_t enable, uint32_t frame_kind, int32_t flag_7, int32_t flag_8); /* 0x03081524 */
uint32_t af_ctx_flag_with_override(uint32_t context); /* 0x030815fc */
uint32_t af_request_value_00(uint32_t context); /* 0x03081648 */
uint32_t af_request_value_04(uint32_t context); /* 0x030816e4 */
uint32_t af_ctx_descriptor_flag_unless_lens_word(uint32_t context); /* 0x030817ac */
uint32_t af_ctx_rate_gate_blocked(uint32_t context); /* 0x030817f8 */
void af_ctx_apply_rate_position(uint64_t param_1, int16_t param_2, int32_t param_3, int32_t param_4); /* 0x03081890 */
int32_t af_ctx_offset_clamp(uint32_t context, int16_t value, int32_t flag); /* 0x030818d4 */
int32_t af_request_gate(uint32_t context); /* 0x03081a34 */
void af_request_scale_six_bytes(uint16_t v[3]); /* 0x03081a8c */
int32_t af_ctx_first_area_index(uint32_t context); /* 0x03081ae4 */
int32_t af_alt_mode_half_sum(uint32_t context, uint32_t zero); /* 0x03081b4c */
uint32_t af_lens_cfg_flag(void); /* 0x03081c1c */
uint32_t af_lens_cfg_7200ae_is_set(void); /* 0x03081c24 */
uint32_t af_mode_selector_is_2(uint32_t mode, uint32_t selector); /* 0x03081c40 */
uint32_t af_ctx_rate_source_word(uint32_t context); /* 0x03081c50 */
uint64_t af_ctx_lens_ready_flag(uint32_t context); /* 0x03081ce4 */
uint32_t af_mode_selector_is_3(uint32_t mode, uint32_t selector); /* 0x03081f7c */
uint32_t af_ctx_value_or_4(uint32_t context); /* 0x03081f8c */
uint32_t af_ctx_rate_class_value(uint32_t context); /* 0x03082148 */
uint32_t af_ctx_rate_limit(uint32_t context, int32_t force_alt); /* 0x030821b0 */
_Bool af_lens_check_rate_class_is_2(uint32_t context); /* 0x03082528 */
uint32_t af_rate_mode2_active(uint32_t context); /* 0x03082560 */
_Bool af_lens_check_rate_class_is_3(uint32_t context); /* 0x03082598 */
uint32_t af_rate_mode3_active(uint32_t context); /* 0x030825d0 */
_Bool af_lens_check_rate_class_is_4(uint32_t context); /* 0x03082608 */
uint32_t af_rate_mode4_active(uint32_t context); /* 0x030828e0 */
uint32_t af_move_selector_lookup(uint32_t mode, uint32_t row, uint32_t column); /* 0x03082918 */
int32_t af_frame_mode_kind_match_never(uint32_t kind, uint32_t value); /* 0x03082ce4 */
uint16_t af_config_by_source_count(uint32_t count, int32_t rate_class); /* 0x0308b1f8 */
uint32_t block_04b7fe00_copy_to(uint64_t arg0); /* 0x0308c6cc */
uint32_t block_04b7ff2c_copy_to(void *arg0); /* 0x0308c83c */
uint32_t block_04b8172c_copy_to(uint64_t arg0); /* 0x0308c974 */
uint32_t block_04b81a2c_copy_to(uint64_t arg0); /* 0x0308ca40 */
void adjustment_classify_output_query(const uint8_t *pixels, const uint8_t *edges, int32_t crop_mode, int32_t rotation, const int16_t *values, const int16_t *column_edges, const int16_t *row_edges, int32_t accumulate_values, int32_t region_count, const void *regions, int32_t *scores, uint32_t score_count, int32_t *category); /* 0x0308cab8 */
void adjustment_adapt_output_query_classification(const uint8_t *pixels, const uint8_t *edges, int32_t crop_mode, int32_t rotation, const int16_t *values, const int16_t *column_edges, const int16_t *row_edges, int32_t accumulate_values, int32_t region_count, const void *regions, int32_t reset, int32_t *category); /* 0x0308d28c */
uint32_t block_04b81b58_copy_to(uint64_t arg0); /* 0x0308d850 */
void adjustment_average_output_grid_rectangles(const int16_t *values, int16_t *output, int32_t columns, int32_t rows, const int16_t *column_edges, const int16_t *row_edges, int32_t column_divisor, int32_t row_divisor, int32_t column_offset, int32_t row_offset); /* 0x0308d884 */
uint32_t adjustment_test_quad_cross_products(int32_t param_1, int32_t param_2, int32_t param_3, int32_t param_4, int32_t param_5, int32_t param_6, int32_t param_7, int32_t param_8, int32_t param_9, int32_t param_10); /* 0x0308da84 */
void adjustment_swap_values(int32_t *values, int32_t first, int32_t second); /* 0x0308db08 */
void adjustment_select_output_query_shape(void *base, int32_t group, int32_t row, int32_t width, int32_t height, int32_t axis, int32_t threshold); /* 0x0308db24 */
void adjustment_collect_output_query_histograms(const uint16_t *grid, int32_t groups, int32_t columns, int32_t rows, int32_t column_margin, int32_t row_margin, void *base); /* 0x0308de84 */
void adjustment_map_sample_categories(const struct adjustment_sample_group *groups, const struct adjustment_sample_map *map, int32_t columns, int32_t rows, struct adjustment_label_row *labels); /* 0x0308e1b8 */
void adjustment_sum_sample_categories(const struct adjustment_sample_group *groups, int32_t count, uint32_t totals[8]); /* 0x0308e250 */
void adjustment_compute_output_edge_histograms(const uint8_t *source, int32_t columns, int32_t rows, int32_t mode, int16_t offset, int32_t output_columns, int32_t output_rows, uint16_t *output); /* 0x0308e5dc */
int32_t adjustment_label_output_grid(const uint16_t *source, int16_t *labels, int32_t columns, int32_t rows, uint32_t value); /* 0x0308eb04 */
void adjustment_merge_grid_labels(struct adjustment_label_row *grid, int32_t *parents, int32_t first_column, int32_t first_row, int32_t second_column, int32_t second_row); /* 0x0308edf8 */
void adjustment_merge_output_grid_neighbors(int16_t *grid, int16_t *copy, int32_t *parents, int32_t columns, int32_t rows); /* 0x0308ee64 */
int32_t adjustment_normalize_output_grid(const uint16_t *source, int32_t columns, int32_t rows, uint32_t value, int16_t *labels); /* 0x0308effc */
int32_t adjustment_count_values_in_range(int32_t *counts, int32_t rows, const struct adjustment_count_row *values, int32_t column, int32_t lower, int32_t upper, int32_t minimum, int32_t maximum); /* 0x0308f27c */
int32_t adjustment_sum_selected_differences(const int32_t *values, int32_t rows, uint32_t offset, int32_t mask); /* 0x0308f2e8 */
void adjustment_reject_output_history_categories(int32_t groups, uint64_t unused, const struct adjustment_count_row *history, int32_t history_count, uint8_t *base); /* 0x0308f354 */
int32_t adjustment_push_output_grid_history(const int32_t *values, uint64_t unused, int32_t divisor, int32_t *history); /* 0x0308f750 */
int32_t adjustment_cluster_output_grid(const uint8_t *pixels, int32_t columns, int32_t rows, uint16_t *labels); /* 0x0308f844 */
void adjustment_select_output_query_candidates(void *base, int32_t axis, int32_t alternate, int32_t groups, int32_t threshold_policy); /* 0x03090128 */
void adjustment_apply_output_query_shapes(int32_t groups, int32_t axis, uint32_t unused2, uint32_t unused3, int32_t threshold, uint32_t unused5, uint32_t unused6, int32_t width, int32_t height, void *base); /* 0x0309067c */
void adjustment_initialize_output_query_rows(int32_t group, int32_t count, uint32_t first, uint32_t second, void *base); /* 0x03090b24 */
void adjustment_build_output_query_groups(const uint8_t *pixels, const uint16_t *source, const uint16_t *planes, const int16_t *values, int32_t columns, int32_t rows, int32_t minimum_pixels, int32_t column_divisor, int32_t row_divisor, int32_t groups, int32_t rotation, int32_t accumulate_values, const int16_t *policy, void *base, int16_t *selection, int32_t *total, uint32_t *enabled, int32_t *colors); /* 0x03091d5c */
void adjustment_sum_output_query_rows(uint32_t *param_1, uint32_t param_2, uint32_t param_3, int32_t param_4, int64_t param_5); /* 0x03092158 */
void adjustment_collect_largest_output_queries(uint32_t *output, int32_t columns, int32_t rows, int32_t groups, const int32_t *base, const int16_t *selection, const uint16_t *planes); /* 0x03092350 */
void adjustment_accumulate_output_query_grid(uint32_t *totals, const uint8_t *query_base, int32_t columns, int32_t rows, const int16_t *selection, const uint16_t *planes); /* 0x03092684 */
void adjustment_normalize_output_query_totals(int32_t *totals, int32_t columns, int32_t rows, int32_t pixels, int32_t rotation); /* 0x030927e4 */
int32_t adjustment_classify_output_queries(const uint8_t *base, const uint16_t *planes, const int16_t *selection, int32_t columns, int32_t rows, int32_t pixels, int32_t groups, int32_t rotation, const int16_t *calibration, int32_t *totals, int32_t *scores); /* 0x03092c48 */
void adjustment_reject_output_query_categories(int32_t groups, int32_t axis, int32_t pixels, void *base); /* 0x03092f80 */
void adjustment_reject_output_query_colors(int32_t groups, uint32_t axis, int32_t reference, int32_t span, int32_t pixels, const int32_t *color, int32_t enabled, int32_t *records); /* 0x030933c4 */
uint8_t af_exposure_class_config_lookup(uint32_t selector); /* 0x03097098 */
uint32_t af_exposure_kind_select(int32_t mode, uint32_t subject, uint32_t selector, int16_t position, uint32_t group, uint32_t variant); /* 0x03097118 */
void af_exposure_triple_select(const struct AfExposureTripleInput *in, struct AfExposureTripleOutput *out); /* 0x030977d8 */
void af_frame_rate_slot_set(uint32_t rate); /* 0x0309a3b4 */
void adjustment_calculate_color_statistics(const uint8_t *request, uint8_t *result); /* 0x0309f284 */
void imgdc_task_entry(void); /* 0x0309f5ec */
int32_t capture_create_request_task(void); /* 0x030a118c */
void imgdc_start_outer(const void *buffer); /* 0x030a1204 */
void imgdc_request_done_callback(void); /* 0x030a124c */
uint64_t imgdc_dispatch_state_event(const struct imgdc_state_entry *const *table, uint32_t state, int32_t event); /* 0x030a12ac */
uint8_t *imgdc_receive_buffer(void); /* 0x030a130c */
uint8_t *imgdc_event_record(void); /* 0x030a1334 */
int32_t imgdc_post_event(uint16_t event, const void *payload, uint32_t size); /* 0x030a1340 */
void af_stream_result_post(uint32_t ok, const void *job, const uint64_t *a, const uint16_t *b, uint32_t c); /* 0x030a1460 */
void af_move_timer_b_post_157f(void); /* 0x030a14c4 */
void af_move_timer_a_post_157e(void); /* 0x030a14ec */
void af_drive_command_done_event_1591(void); /* 0x030a1534 */
void af_drive_drain_events(void); /* 0x030a1554 */
void af_drive_service_stop_request(void); /* 0x030a15d0 */
void af_copy_0x400_bytes(uint32_t *destination, const uint32_t *source); /* 0x030a1634 */
void af_move_report_table_copy(uint64_t *destination, const uint64_t *source); /* 0x030a1650 */
uint32_t af_move_report_subtract_bias(uint32_t *planes, const int32_t *size_a, uint64_t *sums, const int32_t *size_list, const int64_t *gains_in); /* 0x030a1a38 */
uint32_t af_move_report_fill(const uint8_t *report, uint8_t *planes, uint64_t *table, uint32_t unused_a, int16_t unused_b); /* 0x030a1cac */
void hw_timer_arm_with_flag(const uint32_t *record, uint32_t *flag, void (*callback)(void)); /* 0x030a1dc4 */
void af_sensor_line_offset_pair_submit(uint64_t a, uint64_t b, uint32_t c); /* 0x030a1e78 */
void af_area_to_rect(void *out, uint64_t b, uint64_t c, uint64_t d); /* 0x030a1fb4 */
void af_clamp_window_to_512(uint32_t size[2], int32_t pos[2]); /* 0x030a2028 */
void af_area_to_clamped_rect(uint8_t *out, uint32_t mode, uint64_t area, uint64_t d, uint64_t e); /* 0x030a208c */
uint32_t af_move_timing_changed(uint32_t key, uint32_t probe, uint32_t reference, uint32_t period, int32_t second_flag); /* 0x030a215c */
uint32_t af_feature_enabled(int32_t a, int32_t b); /* 0x030a2210 */
uint32_t af_frame_class_in_1_2(uint32_t size_x); /* 0x030a2270 */
uint32_t af_drive_mode_table_lookup(uint64_t size_x, int32_t b, uint32_t c); /* 0x030a2290 */
void af_frame_size_notify(uint32_t size_x, uint32_t param_2, uint16_t half_0c, uint32_t word_10); /* 0x030a22e8 */
int64_t af_class_from_mode(int32_t flag, uint32_t mode); /* 0x030a2414 */
uint32_t af_move_values_differ(uint64_t unused, int32_t key_a, uint32_t selector_a, uint8_t kind_a, int16_t value_a, int32_t key_b, uint32_t selector_b, uint8_t kind_b, uint16_t value_b, uint32_t p10, int16_t p11); /* 0x030a27a4 */
uint32_t af_move_check_by_flags(int32_t a, uint32_t b, int32_t c, uint32_t key, uint32_t selector, uint8_t kind, int16_t value, uint32_t p8, uint16_t p9); /* 0x030a2888 */
uint16_t af_move_record_half_0e(const uint8_t *record); /* 0x030a2964 */
void af_move_record_apply(const int32_t *input); /* 0x030a296c */
void imgdc_start(const struct AfImgdcStartBuffer *buffer); /* 0x030a2b10 */
void af_phase_frame_stage_prepare(void); /* 0x030a2ed8 */
uint32_t af_router_imgdc_state_zero(void); /* 0x030a33a4 */
void af_move_request_post(void *callback_a, void *callback_b, void *callback_c, const void *record); /* 0x030a33f4 */
void af_move_result_post(void (*callback)(void), const void *message); /* 0x030a3430 */
void af_move_hold_request_post(void); /* 0x030a3460 */
void af_move_request_post_with_callback(void (*callback)(void)); /* 0x030a3480 */
uint32_t af_router_move_machine_idle(void); /* 0x030a34a4 */
void af_move_post_15c6(uint64_t callback, const void *request); /* 0x030a34b8 */
void af_move_post_15ce(void); /* 0x030a34e8 */
void af_move_request_fetch(void *request); /* 0x030a3508 */
void af_move_post_done(const void *requester, uint32_t a, uint32_t b); /* 0x030a351c */
void af_move_post_15c8(void (*callback)(void)); /* 0x030a3548 */
void af_move_post_retry(void (*callback)(void), uint32_t arg); /* 0x030a356c */
uint32_t af_session_claim_lens_slot(uint8_t *lens_state); /* 0x030a4154 */
void imgdc_state_04645284_init(void); /* 0x030a4570 */
void af_lens_prepare_current(void); /* 0x030a45e8 */
void af_lens_prepare_step(void); /* 0x030a463c */
void af_lens_prepare_with_key(uint32_t key); /* 0x030a46fc */
void af_lens_prepare_begin(void); /* 0x030a57a0 */
void imgdc_state_04645298_init(void); /* 0x030a5884 */
void imgdc_state_046455f0_init(void); /* 0x030a6f2c */
void af_imgdc_state_04c11890_init(void); /* 0x030aa828 */
uint32_t af_imgdc_state_04c11890_is_zero(void); /* 0x030aaec4 */
void imgdc_state_04ae4bd0_init(void); /* 0x030ab720 */
uint32_t af_move_hold_while_finishing(void); /* 0x030ab754 */
void af_move_save_context(void); /* 0x030ab768 */
void af_move_run_completion_callback(void); /* 0x030ab7bc */
uint32_t af_move_on_drive_done_finish(void); /* 0x030ab7ec */
void af_move_fill_slot(const uint8_t *source); /* 0x030ab81c */
uint32_t af_move_result_code(void); /* 0x030ab908 */
uint32_t af_move_note_event(void); /* 0x030ab930 */
uint32_t af_move_on_report_request(void); /* 0x030ab968 */
void af_move_timer_b(uint32_t enable); /* 0x030aba70 */
void af_move_timer_a(uint32_t enable); /* 0x030abad0 */
void af_move_timer_b_expired(void); /* 0x030abb34 */
void af_move_timer_a_expired(void); /* 0x030abb48 */
uint32_t af_move_prepare_needed(uint32_t lens_key); /* 0x030abb5c */
void af_move_send_zero_delta(void); /* 0x030abba4 */
void af_move_drive_done(void); /* 0x030abc14 */
void af_move_post_start(void); /* 0x030abc40 */
void af_move_post_15ac(void); /* 0x030abc60 */
void af_move_prepare_done(void); /* 0x030abc80 */
uint32_t af_move_schedule_start(void); /* 0x030abcac */
uint32_t af_move_on_drive_done_waiting(void); /* 0x030abcd0 */
void af_simple_move_send(void); /* 0x030abcf0 */
void af_simple_move_copy_request(void); /* 0x030abda8 */
uint32_t af_move_on_simple_request_busy(void); /* 0x030abde8 */
void af_move_copy_request(void); /* 0x030abe18 */
uint64_t af_move_should_defer(void); /* 0x030abf04 */
void af_move_submit_direct(void); /* 0x030ac094 */
void af_move_request_fill_callback(uint32_t skip_fill); /* 0x030ac134 */
uint32_t af_move_on_hold_request(void); /* 0x030ac160 */
uint32_t af_move_on_hold_request_busy(void); /* 0x030ac550 */
uint32_t af_move_hold_while_driving(void); /* 0x030ac570 */
void af_move_state_record_apply(void); /* 0x030ac594 */
void af_move_send_lens_request(void); /* 0x030ac6c4 */
uint32_t af_move_on_deferred_ready(void); /* 0x030ac7d0 */
uint32_t af_move_on_prepare_done(void); /* 0x030aca94 */
uint64_t af_move_finish_after_prepare(void); /* 0x030acab0 */
uint32_t af_move_on_drive_done_moving(void); /* 0x030acb34 */
uint32_t af_move_on_start(void); /* 0x030acbd4 */
uint32_t af_move_on_defer_timer(void); /* 0x030acc60 */
uint32_t af_move_on_finish_timer(void); /* 0x030ace34 */
uint32_t af_move_on_request_idle(void); /* 0x030acfec */
uint32_t af_move_on_request_ready(void); /* 0x030ad054 */
uint32_t af_move_on_request_arm_retry(void); /* 0x030ad188 */
uint32_t af_simple_move_on_request_idle(void); /* 0x030ad1bc */
uint32_t af_simple_move_on_retry(void); /* 0x030ad1fc */
uint32_t af_move_on_cancel_request(void); /* 0x030ad2ec */
void af_move_machine_init(void); /* 0x030ad348 */
uint32_t af_move_machine_is_idle(void); /* 0x030ad3a8 */
void af_drive_request_state_pack(const uint8_t *source, uint8_t *destination); /* 0x030ad3c4 */
int32_t af_drive_direction_allowed(int16_t step); /* 0x030ad454 */
void af_drive_report_result(int32_t code, int16_t position, uint32_t direction); /* 0x030ad4bc */
void af_drive_call_progress_callback(void); /* 0x030ad4ec */
void af_drive_store_begin_request(void); /* 0x030ad518 */
uint32_t af_drive_on_begin_request(void); /* 0x030ad558 */
uint32_t af_drive_on_set_buffer(void); /* 0x030ad584 */
uint32_t af_drive_on_position_sample(void); /* 0x030ad5c0 */
void af_drive_report_success_at_position(void); /* 0x030ad608 */
uint32_t af_drive_report_success_enter_stage5(void); /* 0x030ad658 */
uint32_t af_drive_on_interrupt(void); /* 0x030ad67c */
void af_drive_send_zero_move(void); /* 0x030ad6c8 */
void af_drive_send_deferred_move(void); /* 0x030ad6fc */
void af_drive_move_done_event_158d(void); /* 0x030ad788 */
void af_drive_prepare_done_event_158b(void); /* 0x030ad7a8 */
void af_drive_range_done_event_1590(void); /* 0x030ad7e8 */
void af_drive_refresh_prepare_state(void); /* 0x030ad808 */
void af_drive_slot_block_build(uint8_t *buffer); /* 0x030ad830 */
void af_drive_buffer_load_and_submit(const void *buffer); /* 0x030ad8f0 */
void af_drive_send_prepare(void); /* 0x030ad9a0 */
uint32_t af_lens_status_ok(void); /* 0x030ada4c */
uint32_t af_drive_on_command_done(void); /* 0x030ada7c */
uint32_t af_drive_on_range_done(void); /* 0x030adab8 */
void focus_send_target_delta(void); /* 0x030adaf4 */
void focus_send_relative_step(void); /* 0x030adb64 */
void af_frame_record_load(uint32_t index, uint32_t bank); /* 0x030adc10 */
void af_frame_size_message_submit(uint32_t count); /* 0x030add68 */
void af_frame_size_send(void); /* 0x030adddc */
void af_frame_mode_record_submit(void); /* 0x030ade24 */
void af_drive_log_exposure_state(void); /* 0x030adeb4 */
void af_drive_log_exposure_compare(void); /* 0x030ae258 */
void af_drive_frame_apply(void); /* 0x030ae7e0 */
void af_drive_frame_request_defaults(uint8_t *request, uint16_t *rect, uint32_t *params, uint32_t *summary); /* 0x030aea7c */
uint32_t af_drive_detection_hysteresis_update(void); /* 0x030aebb4 */
void af_drive_collect_detections(const uint8_t *record, uint32_t *status, uint8_t *list, uint8_t *count); /* 0x030aecac */
void af_drive_frame_request_build(void); /* 0x030aed94 */
void af_drive_aperture_change_notify(void); /* 0x030af418 */
void af_drive_latch_scan_setup(void); /* 0x030af44c */
uint32_t af_drive_on_latch_setup_stage8(void); /* 0x030af6b4 */
uint32_t af_drive_on_latch_setup_stage7(void); /* 0x030af6cc */
uint32_t af_drive_on_latch_setup_stage5(void); /* 0x030af6e4 */
uint32_t af_drive_scan_active(void); /* 0x030af6fc */
void af_drive_release_buffers(void); /* 0x030af734 */
void af_drive_stop_timer_if_flagged(void); /* 0x030af7a8 */
uint32_t af_drive_on_sample_ack_stage6(void); /* 0x030af7d0 */
uint32_t af_drive_forward_1592(void); /* 0x030af7f4 */
uint32_t af_drive_forward_15ce(void); /* 0x030af810 */
uint32_t af_drive_forward_15c9(void); /* 0x030af82c */
uint32_t af_drive_forward_15c7(void); /* 0x030af848 */
uint32_t af_drive_forward_15c6(void); /* 0x030af864 */
void af_drive_stop_streams(void); /* 0x030af880 */
uint32_t af_drive_leave_stage(uint32_t flag); /* 0x030af8b0 */
uint32_t af_drive_on_set_mode_15d0(void); /* 0x030afac8 */
uint32_t af_drive_on_command_15e2(void); /* 0x030afae8 */
uint32_t af_drive_on_command_15e1(void); /* 0x030afb00 */
void af_drive_send_range(void); /* 0x030afb28 */
uint32_t af_drive_on_set_range_request(void); /* 0x030afc88 */
uint32_t af_drive_on_prepare_done(void); /* 0x030afce0 */
void af_slot_request_fill(uint8_t *slot, uint8_t *source); /* 0x030afd04 */
uint32_t af_drive_on_slot_setup(void); /* 0x030aff78 */
uint32_t af_drive_on_lens_ready_stage5(void); /* 0x030b017c */
void af_drive_arm_timers(void); /* 0x030b021c */
void af_drive_prepare_stage_begin(void); /* 0x030b0380 */
void af_drive_timer2_tick(void); /* 0x030b03f0 */
void af_drive_latch_focus_position_callback(void); /* 0x030b049c */
void af_drive_frame_id_callback(void); /* 0x030b0530 */
void af_drive_apply_stream_state(uint32_t *out); /* 0x030b06f0 */
void af_drive_build_scan_request(void); /* 0x030b07ac */
void af_drive_prepare_stage_setup(void); /* 0x030b129c */
uint32_t af_drive_on_prepare_stage_done(void); /* 0x030b1558 */
void af_drive_load_frame_request(void); /* 0x030b1d44 */
uint32_t af_drive_on_load_request_stage7(void); /* 0x030b1e2c */
uint32_t af_drive_on_load_request_stage5(void); /* 0x030b1e44 */
uint32_t af_drive_on_next_step_request(void); /* 0x030b1e74 */
void af_drive_frame_update(uint32_t suppress_check); /* 0x030b1fc8 */
uint32_t af_drive_on_lens_event_stage7(void); /* 0x030b27f4 */
uint32_t af_drive_on_position_stage7(void); /* 0x030b2958 */
uint32_t af_drive_finish_stage(void); /* 0x030b2b04 */
uint32_t af_drive_on_finish_request_stage8(void); /* 0x030b2e1c */
uint32_t af_drive_on_finish_request_stage7(void); /* 0x030b2e30 */
uint32_t af_drive_on_finish_request_stage5(void); /* 0x030b2e44 */
void af_drive_issue_next_move(void); /* 0x030b2e58 */
void af_drive_complete_move(void); /* 0x030b2fc0 */
uint32_t af_drive_on_move_done_stage5(void); /* 0x030b30ec */
void af_drive_check_move_end(void); /* 0x030b310c */
uint32_t af_drive_on_lens_event_stage9(void); /* 0x030b3218 */
uint32_t af_drive_on_lens_event_stage8(void); /* 0x030b3288 */
uint32_t af_drive_on_lens_event_stage5(void); /* 0x030b32f8 */
uint32_t af_drive_complete_move_result(void); /* 0x030b3370 */
uint32_t af_drive_on_move_end_stage8(void); /* 0x030b3514 */
uint32_t af_drive_on_move_done_stage8(void); /* 0x030b3570 */
uint32_t af_drive_on_move_end_stage6(void); /* 0x030b3594 */
uint32_t af_drive_on_start_request(void); /* 0x030b35ac */
uint32_t af_drive_on_lens_event_stage2(void); /* 0x030b37ec */
uint32_t af_drive_try_idle(void); /* 0x030b3b24 */
uint32_t af_drive_on_event_1594_stage6(void); /* 0x030b3bdc */
uint32_t af_drive_on_move_done_stage6(void); /* 0x030b3c04 */
uint32_t af_drive_on_prepare_done_stage6(void); /* 0x030b3c30 */
uint32_t af_drive_on_lens_event_stage6(void); /* 0x030b3c54 */
uint32_t af_drive_on_set_mode_15d0_stage6(void); /* 0x030b3d84 */
uint32_t af_drive_on_event_1589_stage6(void); /* 0x030b3db0 */
uint32_t af_drive_on_finish_request_stage3(void); /* 0x030b3f30 */
uint32_t af_drive_command_enabled(void); /* 0x030b4380 */
uint32_t af_drive_on_lens_command_request(void); /* 0x030b4394 */
uint32_t af_third_on_move_done_state5(void); /* 0x030b62ac */
void imgdc_state_04d6fd78_init(void); /* 0x030b85dc */
void af_move_request_source_fetch(void *request); /* 0x030b8690 */
void af_slot_release_user2_forward(void); /* 0x030b86a4 */
uint32_t af_machine3_frame_count_b(uint32_t sensor_mode, int16_t select_a, uint32_t mode_index, uint32_t select_b, int16_t select_c); /* 0x030b892c */
void af_machine3_frame_counts(uint32_t table_mode, uint32_t flag, uint32_t word_ee94, const struct AfFrameCountRecord *record, uint8_t *count_a, uint8_t *zero, uint8_t *count_b, uint32_t *use_previous); /* 0x030b89a4 */
uint32_t af_slot_find_by_state(const struct AfFrameSlotTable *table, uint32_t state); /* 0x030b9600 */
void af_slot_set_state(struct AfFrameSlotTable *table, uint32_t state, uint32_t index); /* 0x030b9640 */
uint32_t af_slot_find_with_user(const struct AfFrameSlotTable *table, uint32_t user); /* 0x030b9664 */
void af_slot_add_user(struct AfFrameSlotTable *table, uint32_t user, uint32_t index); /* 0x030b96ac */
uint32_t af_slot_users_equal(const struct AfFrameSlotTable *table, uint32_t user, uint32_t index); /* 0x030b96e0 */
void af_slot_clear_word_10(struct AfFrameSlotTable *table, uint32_t index); /* 0x030b9724 */
void af_slot_table_select(struct AfFrameSlotTable **out); /* 0x030b9748 */
uint32_t af_slot_unreferenced(const struct AfFrameSlotTable *table, uint32_t index); /* 0x030b9770 */
void af_slot_remove_user(struct AfFrameSlotTable *table, uint32_t user, uint32_t index); /* 0x030b97cc */
uint32_t af_slot_acquire(uint32_t request); /* 0x030ba0a8 */
void af_frame_window_subject_handoff_apply(void); /* 0x030ba790 */
int af_drive_move_possible(void); /* 0x030bb468 */
uint32_t af_stream_pending_flag(void); /* 0x030bb5dc */
void af_drive_cancel_noop(void); /* 0x030bbf54 */
void af_drive_result_callback_fire(uint32_t code, int32_t position, uint32_t direction); /* 0x030bbfb8 */
void af_drive_lens_command_16d3_send(void); /* 0x030bc074 */
int32_t af_third_drive_complete_move_result(void); /* 0x030bc87c */
void af_slot_users_update(void); /* 0x030bcb38 */
void af_slot_release_consumer(uint32_t value); /* 0x030bcd18 */
void af_slot_release_user2(void); /* 0x030bce44 */
uint32_t af_slot_take_for_stream_b(void); /* 0x030bce7c */
uint32_t af_slot_state3_index_acquire(void); /* 0x030bcf38 */
void af_slot_info_get(uint32_t index, struct AfFrameSlotInfo *out); /* 0x030bcf90 */
void af_stream_b_start_from_slot(void); /* 0x030bd018 */
void af_slot_set_geometry_all(const struct AfFrameSlotInfo *info); /* 0x030bd210 */
void af_slot_mark_filled(uint32_t index); /* 0x030bd294 */
uint32_t af_slot_state3_index_peek(void); /* 0x030bd2d8 */
void af_stream_b_rearm_from_slot(void); /* 0x030bd398 */
void af_stream_b_complete_step(void); /* 0x030bd50c */
void af_stream_b_done(uint32_t status); /* 0x030bd5a8 */
void af_drive_stream_start(uint32_t mode); /* 0x030bd6e8 */
void af_stream_rearm_next_slot(void); /* 0x030bda4c */
void af_stream_restart_if_ready(void); /* 0x030bdc30 */
void af_stream_rearm_if_pending(void); /* 0x030bdd34 */
void af_stream_ready_step(void); /* 0x030bddd8 */
void af_stream_done(uint32_t ok, const void *job, const uint64_t *a, const uint16_t *b, uint32_t c); /* 0x030bde78 */
void af_sensor_mode_class_pair(uint32_t mode, uint32_t out[2]); /* 0x030bded0 */
void af_stream_mode_code_from_mode(uint32_t mode); /* 0x030be8b4 */
void af_frame_id_clear(uint32_t frame_flag, uint32_t mode_flag, uint8_t *value, uint8_t *id); /* 0x030be950 */
uint32_t af_move_frame_id_byte(uint32_t flag_a, uint32_t flag_b, uint32_t selector, uint32_t index); /* 0x030be9b4 */
void af_frame_value_advance(uint8_t *frame_value, uint8_t frame_id); /* 0x030be9f4 */
void af_detection_rect_relative_to_origin(uint64_t mode, const uint32_t *area, uint16_t scale, const uint32_t pair[2], const uint32_t unit[2], uint8_t *list); /* 0x030bead0 */
uint32_t af_machine3_mode_bit14_changed(void); /* 0x030bf690 */
uint8_t af_machine3_mode_bit14(void); /* 0x030bf6d0 */
void af_machine3_mode_request_submit(void); /* 0x030bf83c */
void af_drive_log_usb_exp_tg(uint32_t drive_word_4f8, uint32_t size_x, uint32_t frame_c, uint32_t frame_d, uint32_t frame_e, int16_t frame_f, uint16_t drive_word_504, uint32_t slot_index); /* 0x030bfb30 */
void af_drive_log_frame_dump(uint32_t prepare_value, uint32_t size_x, uint32_t frame_mode); /* 0x030c040c */
uint32_t af_slot_available(void); /* 0x030c136c */
void af_slot_free(uint32_t index); /* 0x030c1380 */
void *af_slot_context_get(uint32_t index); /* 0x030c1394 */
void af_frame_window_release_notify(void); /* 0x030c142c */
uint32_t af_slots_all_released(void); /* 0x030c14f0 */
void af_frame_window_post_15d5(void); /* 0x030c1584 */
void af_frame_window_step(uint8_t *count, uint8_t *limit, int32_t mode, uint8_t *lead); /* 0x030c15a4 */
uint8_t af_slot_flag(void); /* 0x030c17d4 */
uint16_t af_sensor_window_param_get(void); /* 0x030c1b10 */
void af_frame_window_advance(void); /* 0x030c1b24 */
void af_timer_33_stop_if_armed(void); /* 0x030c1ba4 */
void af_timer_33_stop_and_notify(void); /* 0x030c1be4 */
void af_frame_window_set(uint32_t enable, uint32_t frame_size); /* 0x030c1cb4 */
uint32_t af_frame_window_flag_get(void); /* 0x030c1d60 */
void af_move_send_sum_of_four(int16_t a, int16_t b, int16_t c, int16_t d); /* 0x030c2908 */
void af_drive_latch_command_15e1_parameter(void); /* 0x030c2978 */
void af_drive_lens_command_send(uint32_t *command); /* 0x030c2a08 */
void af_drive_run_command_15e1(uint32_t argument); /* 0x030c2a5c */
void af_drive_run_command_15e2(void); /* 0x030c2a70 */
uint16_t af_drive_command_15e1_parameter(void); /* 0x030c2a84 */
void af_region_frame_block_build_if_enabled(uint64_t a, uint32_t *block, uint32_t b, uint64_t c); /* 0x030c2a98 */
uint64_t af_region_primary_rect_copy(uint64_t a, uint64_t unused, uint64_t c, uint32_t d, uint8_t *e); /* 0x030c2af4 */
uint32_t af_clock_window_elapsed(uint32_t last, uint32_t long_window); /* 0x030c3de8 */
uint32_t af_rtos_event_wait_forever(uint32_t event, void *reply); /* 0x030c5620 */
void imgdc_query_cache_init(void); /* 0x030c7180 */
void af_report_bias_planes_store(const uint32_t *planes); /* 0x030c9148 */
void af_report_bias_gains_store(const int64_t gains[4]); /* 0x030c916c */
void imgdc_state_04647bec_init(void); /* 0x030ca0a4 */
uint32_t af_move_event_hook(uint32_t event); /* 0x030cbac0 */
uint32_t af_move_direct_mode_off(void); /* 0x030cbae8 */
void af_move_request_source_fill(void *request); /* 0x030cbb18 */
uint32_t af_move_claim_slot(uint8_t *slot); /* 0x030cbb5c */
uint32_t af_sensor_window_follow_area(const uint64_t *slot, const uint8_t *request, const uint32_t *mode_record, char use_tolerance, uint64_t p5, uint64_t p6); /* 0x030cbbb4 */
void af_move_ring_current_clamp_min3(void); /* 0x030cbd18 */
void af_sensor_window_state_apply(const uint16_t *record, uint32_t arg2, uint32_t mode); /* 0x030cbd38 */
void af_sensor_window_state_update(uint16_t p1, uint16_t p2, uint32_t p3, uint32_t p4, int16_t p5, uint32_t p6, uint32_t p7, uint32_t p8, uint32_t p9, int32_t p10, int32_t p11); /* 0x030cbe3c */
uint32_t af_move_early_state_and_clear(void); /* 0x030cbf58 */
void af_move_ring_reset_if_direct_off(void); /* 0x030cbf80 */
void af_move_send_relative(void (*done)(void), int16_t delta, uint32_t direction, uint32_t time, uint32_t delta_valid, uint32_t reserved, uint32_t profile, uint32_t four); /* 0x030cc24c */
uint32_t lens_prepare_state_b(void); /* 0x030cc800 */
void lens_prepare_state_b_set(uint32_t value); /* 0x030cc80c */
uint8_t af_move_state_byte_0d50(void); /* 0x030cc818 */
void table_entry_apply_and_log(uint32_t index); /* 0x030cd360 */
void imgdc_state_block_04647cb0_init(void); /* 0x030d1508 */
void create_s2calcc_task(void); /* 0x030dcbc8 */
void flag_04d1d318_set(void); /* 0x030dcc70 */
int32_t af_session_short_path_primary(void); /* 0x030dcd60 */
int32_t af_session_slots_all_idle(void); /* 0x030dcfdc */
int32_t af_session_short_path_condition(void); /* 0x030df3b8 */
uint32_t sensor_spi_queue_write(const uint32_t pair[2]); /* 0x030e087c */
void frame_timing_slow_row_offsets(uint32_t frame, uint32_t lead, uint32_t whole, uint32_t part, uint32_t *out_a, uint32_t *out_b); /* 0x030e094c */
void sensor_frame_size_class_update(uint32_t frame, int16_t value, int16_t word); /* 0x030e54e8 */
uint32_t af_drive_configure_frame_pipeline(void); /* 0x030e5780 */
void frame_timing_lead_in_units(uint32_t frame, uint32_t period, uint32_t rows_x8, uint32_t wraps, int32_t near_end, uint32_t *lead); /* 0x030e5f04 */
void frame_timing_lead_simple(uint32_t frame, uint32_t first, uint32_t second, uint32_t *out); /* 0x030e6224 */
uint32_t sensor_timing_value_from_config(int16_t value, uint32_t frame); /* 0x030e6248 */
void sensor_ccd_value_from_registers(uint16_t *out); /* 0x030e6538 */
uint32_t sensor_spi_flush(uint32_t argument); /* 0x030e6a58 */
void sensor_spi_clear_register_d0078_if_flag(uint32_t flags); /* 0x030e6b78 */
void sensor_spi_post_flush(void); /* 0x030e6bb8 */
uint32_t sensor_spi_write_mode_registers(void); /* 0x030e6bf0 */
uint32_t sensor_spi_write_ccd_registers(void); /* 0x030e7410 */
void af_sensor_window_shadow_write(void); /* 0x030e7600 */
int af_sensor_row_time_us(uint32_t sensor_mode, uint32_t *out); /* 0x030e7818 */
uint16_t sensor_mode_window_offset(uint32_t frame); /* 0x030e78ac */
void sensor_window_geometry(uint32_t frame, uint32_t unused, uint16_t *w, int32_t *x, int32_t *y, int16_t *p, int16_t *q); /* 0x030e7a4c */
int32_t af_move_size_kind_adjust(uint32_t sensor_mode, int32_t unused, uint32_t flag); /* 0x030e7ca0 */
uint32_t sensor_table_register_read(int16_t value, uint32_t mode, uint32_t variant); /* 0x030e7cfc */
void delay_in_255_chunks(uint32_t value); /* 0x030e7dc0 */
uint32_t sensor_tg_activate(void); /* 0x030e7e0c */
uint32_t af_drive_constant_zero(void); /* 0x030e822c */
uint32_t sensor_readout_time_default(uint32_t frame); /* 0x030e8c68 */
uint32_t sensor_mode_pair_switch(void); /* 0x030e9230 */
_Bool sensor_mode_pair_flag(uint32_t selector, uint32_t sensor_mode); /* 0x030e9720 */
void sensor_spi_write_window_code_registers(void); /* 0x030e97e0 */
void sensor_report_flag_pulse(void); /* 0x030e9878 */
void af_sensor_window_move_start(uint32_t mode, int32_t center, uint32_t *out_start, uint32_t *out_size); /* 0x030e9cb4 */
void af_sensor_window_range_get(uint32_t *lo, int32_t *hi, uint32_t mode); /* 0x030e9f00 */
uint32_t af_move_pair_differs_from_cache(int16_t a, int16_t b); /* 0x030ea030 */
void af_frame_rate_period_delta(uint32_t rate, int16_t *out); /* 0x030ea05c */
_Bool sensor_stream_flag_030fd564_is_one(uint32_t mode); /* 0x030ea118 */
uint32_t af_sensor_mode_line_offset(uint32_t sensor_mode); /* 0x030ea138 */
void sensor_code_to_time_offset(int16_t code, int64_t *out); /* 0x030ea140 */
uint32_t sensor_code_clamp_to_range(uint32_t code, uint32_t size, int32_t mode, int32_t rescale); /* 0x030ea1c0 */
uint16_t sensor_size_code_compute(uint32_t channel, uint32_t size_word, uint32_t mode, uint32_t flag, uint32_t mode_word); /* 0x030ea38c */
uint32_t sensor_gain_enable_from_value(uint32_t mode_word, int16_t value); /* 0x030ea4f4 */
void sensor_code_bounds_compute(int32_t value, uint32_t mode_word, uint32_t variant, uint32_t mode, uint32_t flag, uint16_t *ceiling, uint16_t *floor_value); /* 0x030ea68c */
uint16_t sensor_value_to_register_code(uint32_t unused0, uint32_t passthrough1, uint32_t unused2, uint32_t unused3, uint32_t unused4, int16_t value, uint32_t mode, uint32_t flag); /* 0x030ea818 */
void sensor_timing_offset_from_registers(int16_t *out); /* 0x030eab7c */
uint32_t sensor_cycles_apply_config_offset(uint32_t value); /* 0x030ead54 */
int32_t af_readout_bytes_adjusted(int32_t base); /* 0x030eadb8 */
struct SensorReadoutWindow sensor_readout_window_compute(uint32_t frame, const struct SensorReadoutParams *params); /* 0x030eae50 */
uint16_t sensor_mode_config_halfword(uint32_t frame); /* 0x030eb090 */
uint32_t sensor_scaled_cycles_div10(uint32_t frame, int32_t mode); /* 0x030eb0b8 */
uint32_t frame_timing_lead_remainder(uint32_t total, const uint32_t *period); /* 0x030eb124 */
void frame_timing_special_mode_compute(const struct FrameTimingState *state, uint32_t *lead, uint32_t *x10, int32_t *wraps, uint32_t *rows, uint32_t *period); /* 0x030eb190 */
void sensor_output_timers_update(uint32_t frame, int16_t window, int16_t sum); /* 0x030eb3bc */
void sensor_channel_code_compute(int16_t previous, uint32_t channel, uint16_t *code, uint8_t *flag, uint32_t *mode, uint32_t key_a, uint32_t key_b, uint32_t one, int16_t window, uint32_t track_flag, uint32_t word_a, uint32_t word_b); /* 0x030eb71c */
void sensor_ccd_registers_update(int16_t value, uint32_t key_a, uint32_t key_b, int16_t code_arg, uint32_t one, uint32_t arg6); /* 0x030ebad4 */
void sensor_channel_percent_compute(int16_t value_a, int16_t value_b, uint16_t *out, uint32_t key_a, uint32_t key_b, int16_t code_arg, uint32_t mode, uint32_t arg6); /* 0x030ebc34 */
void af_sensor_window_regs_update(int16_t previous, uint32_t unused, uint32_t key_a, uint32_t key_b, int16_t window, uint32_t word_a, uint32_t word_b); /* 0x030ebe4c */
void af_move_triple_read(uint32_t selector, uint8_t kind, struct af_move_triple *out); /* 0x030ebf90 */
uint32_t af_move_rate_rounded(uint32_t selector, uint8_t kind); /* 0x030ebfe4 */
void sensor_readout_params_build(uint32_t frame, struct SensorReadoutParams *out); /* 0x030ec070 */
void af_frame_scratch_clear(void); /* 0x030eddf0 */
void af_frame_finish_if_flag6544(void); /* 0x030ede14 */
uint32_t sensor_spi_queue_write_pairs(const uint32_t *pairs, uint16_t count); /* 0x030ede3c */
uint32_t sensor_spi_queue_take(uint32_t size, void *buffer, uint32_t *bytes_out); /* 0x030edea0 */
uint32_t sensor_status_idle_check(uint32_t wait_flag); /* 0x030edf08 */
void sensor_spi_write_window_shadow_registers(void); /* 0x030edf68 */
uint32_t imgdc_channel_value_a_select(uint32_t value); /* 0x030ee074 */
uint32_t imgdc_channel_value_b_select(uint32_t value); /* 0x030ee090 */
void af_frame_noop_hook(void); /* 0x030ee0ac */
void af_frame_step_empty(void); /* 0x030ee0b0 */
uint32_t af_sensor_mode_line_divisor(uint32_t sensor_mode); /* 0x030ee0b4 */
uint32_t af_move_value_differs_from_cache(int16_t value); /* 0x030ee0bc */
_Bool sensor_mode_row_index_is_7(uint32_t frame); /* 0x030ee0d0 */
void sensor_timing_values(uint32_t frame, int16_t value, uint32_t *out3, uint32_t *out4, uint32_t *out5, uint32_t *out6, int32_t *out7, int32_t *out8); /* 0x030ee0ec */
uint32_t sensor_mode_row_in_config_set(uint32_t frame); /* 0x030ee51c */
uint8_t sensor_mode_config_row_count(uint32_t frame); /* 0x030ee558 */
uint32_t sensor_bytes_per_unit(uint32_t frame); /* 0x030ee5d4 */
uint32_t sensor_readout_bits_query(uint32_t frame, int16_t value, uint8_t variant, uint32_t *out_bits, int skip_publish, int publish, const struct SensorReadoutParams *timing, struct SensorReadoutWindow *record); /* 0x030ee6cc */
void frame_timing_lead_quantize(const struct FrameTimingState *state, uint16_t whole, uint16_t part, uint32_t *lead, uint32_t *wraps); /* 0x030eeb08 */
void frame_timing_kind4_compute(const struct FrameTimingState *state, uint32_t *lead, uint32_t *wraps, uint32_t *rows, uint32_t *bits, uint32_t report[14]); /* 0x030eec8c */
uint32_t sensor_readout_bytes_and_window(uint32_t frame, uint32_t geometry_arg, int16_t value, uint8_t variant, uint32_t *out_bits, uint32_t *out_end, int skip_publish, uint32_t *timing, uint64_t *record); /* 0x030ef2fc */
void frame_timing_kind2_compute(const struct FrameTimingState *state, uint32_t *lead, uint32_t *x10, uint32_t *period, void *report, uint32_t z); /* 0x030ef408 */
void af_sensor_exposure_row_count(uint32_t frame, int16_t stream_value, int16_t exposure_value, uint32_t request, uint8_t *out); /* 0x030ef4ec */
uint32_t af_readout_window_geometry(uint32_t frame, struct af_readout_window_geometry *out); /* 0x030f02b0 */
void af_request_readout_time(uint32_t context, int16_t frames, uint32_t rate, uint32_t *out); /* 0x030f05a8 */
int32_t af_capture_exposure_step_solve(uint32_t frame, uint32_t bytes, uint32_t slow, uint32_t fast, uint32_t rows, uint32_t config_byte, uint32_t clock, uint32_t repeat); /* 0x030f082c */
uint32_t af_capture_exposure_step_for_rate(uint32_t frame, uint32_t rate, int16_t *out); /* 0x030f0998 */
void af_capture_exposure_rows_single(uint32_t frame, int16_t a, int16_t b, uint32_t request, uint16_t *out); /* 0x030f0b50 */
void af_capture_exposure_rows_repeat(uint32_t frame, int16_t a, int16_t b, uint32_t request, uint8_t repeat, uint16_t *out); /* 0x030f0c4c */
uint32_t af_candidate_rate_supported(uint32_t mode, int16_t frames, uint32_t rate); /* 0x030f0d5c */
uint32_t exposure_delay_compute(uint32_t frame, int16_t value_x10, uint32_t *within_period, uint32_t *term); /* 0x030f1078 */
uint32_t sensor_round_down_to_unit(uint32_t frame, uint32_t value); /* 0x030f15b0 */
uint32_t sensor_ccd_rows_for_kind(uint32_t frame, const struct SensorReadoutParams *timing, struct SensorReadoutWindow *window); /* 0x030f15e0 */
void sensor_ccd_calc_mode(uint32_t mode); /* 0x030f170c */
uint32_t sensor_ccd_apply_total_rows(uint64_t unused, uint32_t mode); /* 0x030f18f0 */
void sensor_frame_start_sequence(uint32_t unused_kind, int16_t window); /* 0x030f1980 */
void frame_timing_kind5_compute(const struct FrameTimingState *state, uint32_t *lead, uint32_t *x10, uint32_t *wraps, uint32_t *rows, uint32_t *period, void *report, uint32_t z); /* 0x030f1b4c */
void af_sensor_window_regs_update2(const struct af_sensor_window_request *request, uint32_t mode, uint16_t value); /* 0x030f20fc */
void sensor_timing_rebuild(const uint32_t record[5], uint32_t frame, int32_t adjust_arg, uint32_t out[5], uint32_t *carry); /* 0x030f22cc */
void frame_timing_kind1_default_compute(int16_t value, uint32_t frame, int32_t round, uint32_t *period, uint32_t *rows, uint32_t *slow, uint32_t *fast, uint32_t *split, uint32_t *wraps, uint32_t *lead); /* 0x030f274c */
void frame_timing_wrap_lead_compute(const struct FrameTimingState *state, uint32_t clock, int32_t cache_valid, uint32_t cache_arg, uint32_t *wraps_out); /* 0x030f2a3c */
void sensor_timing_record_build(uint32_t mode, int16_t value, int16_t height, uint32_t key, struct SensorTimingRecord *out, uint32_t p6, uint32_t p7); /* 0x030f34a0 */
void sensor_timing_from_state(uint32_t *state, uint32_t device, int32_t adjust, int32_t arg, int32_t *out_remainder, int32_t *out_count, uint8_t *out_flag, uint32_t *out_rows, uint32_t *out_slow, uint32_t *out_fast, uint32_t *out_slow_rows); /* 0x030f3d04 */
uint32_t sensor_readout_time_from_state(uint32_t *state, uint32_t arg_a, uint32_t arg_b); /* 0x030f4ca4 */
uint32_t frame_readout_span_us(const struct FrameTimingState *request, uint32_t unused_w1, uint32_t selector, uint32_t rebuild, uint32_t cache_key); /* 0x030f4de8 */
uint32_t sensor_readout_time_to_window_end(int16_t value, uint32_t frame, int32_t adjust, uint32_t arg); /* 0x030f4fc0 */
void sensor_readout_burst_cycles(int16_t value, uint32_t frame, int32_t adjust, uint32_t arg, int32_t *out); /* 0x030f5130 */
uint32_t sensor_readout_time_for_window(uint32_t frame, int16_t value, int32_t adjust, uint32_t arg); /* 0x030f5334 */
void frame_report_words_fill(uint32_t frame, uint32_t out[14]); /* 0x030f5498 */
void frame_readout_window_compute(const struct FrameTimingState *state, uint16_t *wrap_count_out); /* 0x030f5550 */
uint8_t sensor_mode_reg_byte_18(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030f6894 */
uint8_t sensor_mode_reg_byte_20(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030f6928 */
uint32_t sensor_mode_reg_pair_1c(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030f69bc */
uint32_t sensor_report_word_with_bit3(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030f6a64 */
uint32_t sensor_report_word_with_bit2(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030f6b2c */
void sensor_report_flag_block(uint32_t frame, uint32_t flag, uint32_t out[9]); /* 0x030f6bf4 */
void control_initialize_configuration_buffers(void); /* 0x030f6cc8 */
int32_t control_validate_mode(uint32_t mode, uint32_t *output); /* 0x030f6d6c */
int32_t control_read_table_file(const char *path, void *buffer, uint32_t capacity, struct ControlConfigurationRequest *request); /* 0x030f6de4 */
int32_t control_decode_configuration_hex(uint32_t *output, const uint8_t *text, uint32_t count); /* 0x030f6e78 */
_Bool s54xz_find_configuration_marker(int8_t *param_1, int8_t *param_2, uint64_t param_3, int8_t *param_4, uint64_t *param_5); /* 0x030f6f14 */
int32_t control_decode_configuration_words(struct ControlConfigurationRequest *request); /* 0x030f6f64 */
int32_t control_find_hex_value(const char *start, const char *end, const char *key, uint32_t *value, const char **position); /* 0x030f7120 */
int32_t control_find_text_value(const char *start, const char *end, const char *key, uint32_t maximum, const char **value, uint32_t *length, const char **terminator); /* 0x030f7198 */
int32_t control_parse_configuration_text_header(struct ControlConfigurationRequest *request); /* 0x030f7258 */
int32_t control_validate_configuration_request(struct ControlConfigurationRequest *request); /* 0x030f7568 */
void control_report_configuration_file_status(void); /* 0x030f75cc */
void control_report_comparison_status(void); /* 0x030f77a8 */
void control_load_table_files(void); /* 0x030f7848 */
uint32_t af_drive_initialize_frame_pipeline(void); /* 0x030f7ba0 */
uint32_t af_sensor_ccd_mode_send(uint32_t kind, uint32_t a, uint32_t b); /* 0x030f7dc0 */
void frame_wrap_state_set(uint32_t state); /* 0x030f7e2c */
uint32_t af_frame_window_submit(const void *request, uint16_t *wrap_count_out, uint32_t kind); /* 0x030f7e38 */
uint32_t af_sensor_ccd_registers_send(uint64_t a, uint32_t kind, uint32_t c, uint32_t d, int16_t flags, uint32_t one); /* 0x030f7e74 */
void af_sensor_window_request_send(const struct af_sensor_window_request *request, int16_t previous, uint32_t mode, uint32_t zero_a, uint32_t zero_b, uint16_t value, uint32_t trailing_word); /* 0x030f7eac */
void af_frame_mode_set(uint32_t code); /* 0x030f7f3c */
void frame_timing_stream2_compute(int16_t value, uint32_t frame, uint32_t *period, uint32_t *rows, uint32_t *o1, uint32_t *o2, uint32_t *o3, int32_t *wraps, uint32_t *lead, uint32_t report[14]); /* 0x030f7f48 */
uint32_t sensor_slow_row_cycles_or_keep(uint32_t mode, uint32_t keep); /* 0x030f80f8 */
void af_move_message_pair_store(const uint32_t message[2]); /* 0x030f817c */
void sensor_size_x_store(uint32_t size_x); /* 0x030f8450 */
void sensor_size_y_store(uint32_t size_y); /* 0x030f845c */
uint32_t af_move_triple_rate_rounded(uint32_t size_x, uint8_t size_y); /* 0x030f8468 */
uint32_t af_move_rate_scaled_rounded(uint32_t mode_index, uint32_t kind); /* 0x030f84f8 */
uint32_t sensor_mode_word_get(void); /* 0x030f85ac */
void af_frame_size_record_store(const struct af_frame_size_record *record); /* 0x030f85c4 */
uint32_t sensor_mode_row_number(uint32_t frame); /* 0x030f8640 */
uint32_t sensor_mode_row_first_word(uint32_t frame); /* 0x030f8654 */
uint32_t sensor_mode_row_index(uint32_t frame); /* 0x030f8688 */
uint32_t sensor_window_y_quarter(uint32_t frame); /* 0x030f8c00 */
void sensor_tg_state_log(uint32_t state); /* 0x030f8cac */
void sensor_tg_mode_change_log(uint32_t old_mode, uint32_t mode); /* 0x030f8d08 */
uint32_t sensor_frame_request_setup(const uint8_t *record, uint32_t a, uint32_t b, uint32_t c); /* 0x030f8e60 */
uint8_t sensor_clock_mhz(uint32_t device); /* 0x030f9050 */
uint32_t sensor_ccd_readout_time(void); /* 0x030f90b8 */
void frame_window_time_store(uint32_t frame, uint16_t whole, uint16_t part); /* 0x030f91a8 */
uint32_t sensor_readout_cycles_per_row(uint32_t frame, uint32_t *out); /* 0x030f9264 */
void sensor_tg_set_mode(uint32_t mode); /* 0x030f9344 */
void sensor_tg_set_clock(uint32_t clock); /* 0x030f9424 */
void af_round_bytes_to_multiple_of_8(uint32_t frame, uint32_t *bytes); /* 0x030f949c */
uint64_t sensor_window_cycles_for_selector(uint32_t device, uint32_t frame, uint8_t bits, int16_t value, uint32_t selector, int32_t round_mode); /* 0x030f94b8 */
uint8_t sensor_mode_record_bit13(uint32_t frame); /* 0x030f9660 */
uint8_t sensor_stream_mode_kind(uint32_t frame); /* 0x030f9690 */
uint8_t sensor_mode_record_bit0(uint32_t frame); /* 0x030f96a8 */
uint8_t af_stream_mode_readout_flag(uint32_t frame); /* 0x030f96c0 */
uint8_t sensor_mode_record_bit10(uint32_t frame); /* 0x030f96d8 */
uint8_t af_frame_extra_flag(uint32_t frame); /* 0x030f96f0 */
void af_frame_mode_flags_apply(uint32_t frame); /* 0x030f9928 */
void af_frame_channel_done_handler(void); /* 0x030f995c */
uint32_t sensor_special_readout_numerator(uint32_t frame); /* 0x030f9a18 */
int32_t af_special_mode_code_matches(void); /* 0x030f9a84 */
uint8_t af_read_config_byte_wrapper(uint32_t key); /* 0x030f9b38 */
void frame_drive_value_send(uint8_t kind, uint32_t value); /* 0x030f9b94 */
uint32_t sensor_spi_send(void *buffer, uint16_t entry_count, uint32_t argument); /* 0x030f9c74 */
void af_drive_frame_start_hw(void); /* 0x030f9cd0 */
void af_drive_frame_hw_stop(void); /* 0x030f9d04 */
void af_drive_frame_register_callback_0(void); /* 0x030f9e6c */
void af_drive_frame_register_callback_1(void); /* 0x030f9e98 */
void af_drive_frame_open_timer_2(void); /* 0x030f9ec4 */
void af_drive_frame_unregister_callback_0(void); /* 0x030f9ee4 */
void af_drive_frame_unregister_callback_1(void); /* 0x030f9f18 */
void af_drive_frame_close_timer_2(void); /* 0x030f9f4c */
void af_frame_id_get(uint8_t *flag_a, uint8_t *flag_b); /* 0x030f9f64 */
uint32_t af_frame_id_active_get(void); /* 0x030f9f80 */
void af_frame_id_start(uint8_t id, uint8_t value); /* 0x030f9f8c */
void af_drive_frame_stop(int32_t stop_hw); /* 0x030f9fe8 */
void af_drive_frame_take(uint8_t *id_out, uint8_t *value_out); /* 0x030fa170 */
void af_drive_frame_start_step(uint8_t *frame_value, uint8_t frame_id); /* 0x030fa1d4 */
void af_drive_frame_counter_restart(void); /* 0x030fa20c */
void af_drive_frame_start_callback(void); /* 0x030fa23c */
void af_drive_frame_counter_step(uint8_t *frame_value, uint8_t *frame_id); /* 0x030fa250 */
void af_drive_frame_timer_tick(void); /* 0x030fa29c */
void frame_timing_trace_store_window(uint32_t frame, uint32_t period, uint32_t total, uint32_t lead); /* 0x030fa3b8 */
void af_drive_exposure_time_update(void); /* 0x030fa4e8 */
void frame_timing_trace_store_exposure(uint32_t a, uint32_t b); /* 0x030fa59c */
void frame_timing_trace_store_registers(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e); /* 0x030fa630 */
void af_frame_timing_state_copy(void *out); /* 0x030fa9bc */
void af_frame_size_pair_set(int32_t a, int32_t b); /* 0x030faa20 */
void af_readout_halfword_set(uint16_t value); /* 0x030faaec */
uint32_t sensor_window_selector_lookup(int16_t value, uint32_t key); /* 0x030fabdc */
uint8_t sensor_exposure_row_count_minus_one(uint32_t unused_key, int16_t value, uint32_t result); /* 0x030facf8 */
void sensor_flag_633c_store(uint32_t value); /* 0x030fadc8 */
uint32_t sensor_variant_word(void); /* 0x030fadd4 */
uint32_t sensor_cached_count_per_period_minus_one(uint32_t unused_key, uint32_t selector, uint32_t kind); /* 0x030fade0 */
void word_04d06340_store(uint32_t value); /* 0x030fae14 */
uint32_t sensor_window_use_raw_read(void); /* 0x030fae20 */
void sensor_window_use_raw_write(uint32_t flag); /* 0x030fae2c */
uint32_t af_frame_time_units(void); /* 0x030fae38 */
uint32_t sensor_frame_time_ms(uint32_t rows, uint32_t slow, uint32_t fast, uint32_t split, uint32_t clock); /* 0x030faf40 */
uint32_t sensor_frame_time_us(uint32_t rows, uint32_t slow, uint32_t fast, uint32_t split, uint32_t clock); /* 0x030fafd0 */
uint8_t sensor_frame_record_byte0(uint32_t frame); /* 0x030fb050 */
int32_t sensor_special_readout_bytes(uint32_t frame, struct SensorReadoutWindow *window); /* 0x030fb064 */
uint32_t sensor_readout_bits_adjusted(uint32_t frame, const struct SensorReadoutParams *timing, struct SensorReadoutWindow *rec); /* 0x030fb114 */
void af_drive_slot_record_repack(const uint32_t *in, uint32_t *out); /* 0x030fb5d8 */
void af_drive_frame_refresh_gated(void); /* 0x030fb64c */
uint32_t af_drive_scan_stop(void); /* 0x030fb67c */
uint32_t af_frame_refresh_for_sensor_kind(void); /* 0x030fb694 */
int32_t af_frame_status_flag0_wrapper(void); /* 0x030fb6dc */
void af_move_sum_store(uint32_t sum); /* 0x030fb6f0 */
void log2_millis_forward(uint64_t value, int32_t *out); /* 0x030fb6fc */
uint64_t sensor_exposure_estimate(int16_t value, uint32_t clock, uint8_t bits, uint32_t count, int32_t round_mode); /* 0x030fb7b0 */
uint64_t sensor_window_cycles_timing(uint32_t device, uint32_t frame, uint8_t bits, int16_t value, int32_t round_mode, const struct SensorReadoutWindow *window, uint32_t param_a, uint32_t param_b); /* 0x030fb8bc */
uint64_t sensor_window_cycles(uint32_t device, uint32_t frame, uint8_t bits, int16_t value, int32_t round_mode, void *window); /* 0x030fbd40 */
void sensor_window_readout_time(uint32_t frame, int16_t value, int32_t *out); /* 0x030fc0b8 */
uint32_t af_sensor_window_bytes(uint32_t frame, int16_t a, int16_t b, uint32_t request, uint32_t *chunks, uint32_t *second); /* 0x030fc474 */
void af_lens_command_time_pair(uint32_t frame, int16_t tenths, uint32_t word_08, uint8_t byte_0c, uint32_t word_10, uint32_t *hi, int32_t *lo); /* 0x030fc948 */
uint64_t sensor_readout_time_ms(uint32_t stream, uint32_t count, int32_t round_mode, int16_t value_x10); /* 0x030fcf04 */
void af_frame_id_set(uint8_t id, uint8_t value); /* 0x030fd6cc */
uint64_t control_decode_coordinate_power(int32_t code); /* 0x030fd794 */
uint32_t log2_millis_u64(uint64_t value, int32_t *out); /* 0x030fd84c */
uint32_t log10_scaled_1e8(uint64_t value, uint32_t *out); /* 0x030fd90c */
int64_t round_divide_signed(int64_t numerator, uint64_t divisor); /* 0x030fd968 */
uint64_t exp2_from_hundredths(int16_t value); /* 0x030fda48 */
uint64_t sensor_exp2_millistops(int16_t value); /* 0x030fdab4 */
void sensor_spi_nop(void); /* 0x030fdb28 */
uint32_t sensor_mode_row_word_00(uint32_t frame); /* 0x030fdb3c */
uint32_t sensor_mode_row_word_30(uint32_t frame); /* 0x030fdb68 */
uint16_t sensor_window_field_a(uint32_t frame); /* 0x030fdbec */
uint16_t sensor_mode_row_window_height(uint32_t frame); /* 0x030fdc18 */
int32_t sensor_readout_use_alternate(uint32_t frame); /* 0x030fdc9c */
uint32_t sensor_mode_row_word_24(uint32_t frame); /* 0x030fdcbc */
uint32_t sensor_rows_total(uint32_t frame); /* 0x030fdce8 */
uint32_t sensor_window_total_width(uint32_t frame); /* 0x030fdd40 */
uint32_t sensor_slow_row_cycles(uint32_t frame); /* 0x030fdd9c */
uint32_t sensor_fast_row_cycles(uint32_t frame); /* 0x030fddfc */
uint32_t sensor_slow_row_count(uint32_t frame); /* 0x030fde5c */
uint32_t sensor_readout_scale_limit(uint32_t frame); /* 0x030fdeb8 */
uint16_t sensor_window_field_b(uint32_t frame); /* 0x030fdf14 */
uint32_t sensor_mode_time_base(uint32_t frame); /* 0x030fdf70 */
int16_t sensor_mode_config_limit(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030fdfcc */
uint8_t sensor_mode_for_value(uint32_t frame, int16_t value); /* 0x030fe040 */
uint32_t sensor_mode_config_lines(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030fe0e4 */
uint32_t sensor_mode_config_slow_row_cycles(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030fe17c */
uint32_t sensor_mode_config_fast_row_cycles(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030fe214 */
uint32_t sensor_mode_config_slow_row_count(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030fe2ac */
uint32_t sensor_mode_config_rows_total(uint32_t frame, uint32_t rows, uint32_t mode); /* 0x030fe344 */
int32_t af_frame_units_scale(uint32_t unit, int64_t value, uint32_t constant, uint32_t *out); /* 0x030fe3dc */
uint32_t af_frame_config_time_for_mode(uint32_t frame); /* 0x030fe460 */
void af_frame_stream_fill_word_add(uint32_t stream, uint32_t side, int32_t delta); /* 0x030fe4d8 */
void af_frame_status_read(uint32_t *status); /* 0x030fe538 */
void af_frame_control_read(struct af_frame_control *control); /* 0x030fe580 */
void af_frame_status_write(const uint32_t *status); /* 0x030fe5e8 */
void af_frame_control_write(const struct af_frame_control *control); /* 0x030fe628 */
int32_t af_frame_stream_submit(uint32_t stream); /* 0x030fe734 */
uint32_t af_frame_stream_descriptor_build(const void *source, uint32_t size_words, uint32_t capacity, uint32_t *dest, uint32_t *size_out); /* 0x030fe9d8 */
int32_t af_frame_stream_pair_submit(uint32_t side); /* 0x030ff210 */
int32_t af_frame_streams_prepare(void); /* 0x030ff2a4 */
void af_frame_lens_state_reset(void); /* 0x030ff374 */
void af_frame_register_1_set(int64_t value); /* 0x030ff39c */
void af_frame_register_2_update(uint64_t value); /* 0x030ff3d4 */
void af_frame_control_set_flag0(void); /* 0x030ff54c */
_Bool af_frame_control_enabled(void); /* 0x030ff574 */
void af_frame_registers_d_e_write(void); /* 0x030ff598 */
void af_frame_status_set_bit0(void); /* 0x030ff5e4 */
_Bool af_frame_status_flag0(void); /* 0x030ff60c */
_Bool af_frame_status_flag1(void); /* 0x030ff630 */
void af_frame_initialize_lens_once(void); /* 0x030ff6ec */
int32_t af_frame_prepare_lens_call(void); /* 0x030ff720 */
void frame_status_record_read(uint32_t *record); /* 0x030ff748 */
_Bool af_frame_control_flag1(void); /* 0x030ff7e0 */
uint64_t af_frame_window_start_time(void); /* 0x030ff818 */
uint32_t af_frame_excess_over_3500(void); /* 0x030fff9c */
int32_t af_frame_window_end_time(void); /* 0x0310001c */
uint32_t af_frame_excess_over_1500(void); /* 0x0310006c */
void af_frame_refresh(void); /* 0x031000c0 */
void af_frame_refresh_if_gap_exceeds(void); /* 0x03100124 */
void af_frame_status_log_and_latch(void); /* 0x03100248 */
void af_frame_control_set_value(uint16_t value, int32_t commit); /* 0x031005f4 */
void af_frame_reset(void); /* 0x0310064c */
void *af_frame_stream_buffer(uint32_t stream, uint32_t side); /* 0x031009ec */
uint8_t *af_frame_stream_write_pointer(uint32_t stream, uint32_t side); /* 0x03100a04 */
uint32_t af_frame_stream_free_bytes(uint32_t stream, uint32_t side); /* 0x03100a34 */
void af_frame_stream_fill_word_store(uint32_t stream, uint32_t side, uint32_t value); /* 0x03100a64 */
uint32_t af_frame_stream_fill_word(uint32_t stream, uint32_t side); /* 0x03100a80 */
void af_frame_stream_buffer_clear(uint32_t stream, uint32_t side); /* 0x03100a9c */
void *af_frame_stream_job_buffer(uint32_t stream); /* 0x03100b14 */
void af_frame_stream_result_store(uint32_t stream, uint32_t value); /* 0x03100b9c */
uint32_t af_frame_stream_buffer_size(uint32_t stream); /* 0x03100c04 */
uint32_t af_frame_stream_transfer_size(uint32_t stream); /* 0x03100c7c */
void af_frame_stream_clear(uint32_t stream); /* 0x03100cc0 */
void *af_frame_stream_descriptor(uint32_t stream); /* 0x03100eb0 */
uint32_t af_frame_stream_flag(void); /* 0x03100ef4 */
void af_buffer_block_reset_main(void); /* 0x03101108 */
void af_buffer_block_reset(void); /* 0x031013fc */
void af_imgdc_refresh(void); /* 0x03103638 */
void af_stream_mode_sync(uint32_t enable, uint32_t size_kind); /* 0x031036c0 */
void af_entry_record_fill(struct af_entry_record *record, uint32_t narrow_set); /* 0x03104da0 */
void af_buffer_block_reset_cursors(void); /* 0x03105754 */
void af_config_bytes_apply(uint32_t mode); /* 0x03106334 */
int32_t af_state_gate(void); /* 0x031063f8 */
uint32_t af_mode_status(void); /* 0x03106b8c */
void af_stream_request_block_snapshot(uint32_t *block); /* 0x03107804 */
uint32_t imgdc_current_mode_is_kind3_flag06(void); /* 0x03107ddc */
void af_record_push(const void *record); /* 0x03108568 */
void af_record_pop(void *record); /* 0x03108644 */
uint32_t af_tick_age_limit(void); /* 0x031090bc */
_Bool af_unit_state_word_in_range_3_to_18(void); /* 0x031091ac */
int32_t af_flag_check_locked(void); /* 0x0310936c */
void af_threshold_start(void); /* 0x0310959c */
uint32_t af_stream_mode_config_ready(void); /* 0x031096a4 */
void af_buffer_block_reset_ranges(void); /* 0x03109710 */
void af_mode_pair_forward(uint32_t first, uint32_t second, uint32_t flag); /* 0x0310a50c */
uint32_t af_area_scaled_extent(uint32_t narrow_set, uint32_t shift_one, uint32_t shift_zero, uint32_t kind, const struct af_area_scale_params *params); /* 0x0310a7a4 */
void af_lens_command_history_reset(const uint64_t *message); /* 0x0310ab04 */
void af_lens_command_history_push(const uint64_t *message, uint32_t value, int16_t position, int32_t count); /* 0x0310abb0 */
int32_t af_mode_ready(void); /* 0x0310f8f8 */
void config_a8_gate(void); /* 0x031149c8 */
void af_unit_signed_block_snapshot(uint32_t *block); /* 0x03117284 */
int32_t operation_initialize_capture_task(void); /* 0x03117968 */
void af_buffer_set_install(const struct AfBufferSet *buffers, void (*done)(uint32_t)); /* 0x031179ec */
uint32_t af_queue_post_1634(const void *request); /* 0x03117b34 */
uint32_t af_queue_post_163a(uint32_t word_a, uint32_t word_b, uint64_t duration, void (*callback)(void)); /* 0x03117d8c */
void af_stream_request_block_fill(void *block); /* 0x03117f84 */
uint32_t exposure_set_command_send(uint16_t value, uint16_t b, uint16_t c, uint16_t d); /* 0x031183a4 */
void exposure_state_store(const uint16_t *h); /* 0x03118c30 */
void af_lens_command_submit(const void *message, uint32_t count); /* 0x03118cc0 */
void af_unit_signed_block_fill(void *block); /* 0x03118e68 */
void exposure_apply_command_send(uint32_t value, uint32_t word); /* 0x0311910c */
void af_queue_post_1697(uint32_t word, uint64_t duration, void (*callback)(void)); /* 0x03119248 */
void af_queue_post_1698(void); /* 0x03119298 */
void af_lens_work_request_post_1699(const uint8_t *request); /* 0x031192d4 */
uint32_t af_unit_state_in_range_3_to_18(void); /* 0x03119340 */
uint64_t af_buffer_pool_c_base_get(void); /* 0x0311d4d4 */
void af_buffer_pools_carve(void); /* 0x0311decc */
void af_stream_region_table_update(void); /* 0x0312024c */
void af_frame_slot_exchange(void *dst, void *src); /* 0x03122ca8 */
void af_slot_current_pair_setup(void); /* 0x0312583c */
void af_slot_pair_scaled_setup(void); /* 0x03126070 */
void af_slot_pair_setup(void); /* 0x03126278 */
void af_slot_pair_span_setup(void); /* 0x03126418 */
uint64_t af_buffer_pool_alt_base_get(void); /* 0x0312684c */
uint32_t submit_command_165f_from_second_word(uint64_t ignored, uint32_t value); /* 0x03127b78 */
uint32_t tick_timer_start(uint32_t period); /* 0x031286c0 */
uint32_t tick_timer_stop(void); /* 0x031287cc */
int32_t result_create_event_c3(void); /* 0x0312a808 */
uint32_t chase_dispatch_message(struct ChaseTableEntry *const *table, uint16_t message); /* 0x0312a8d8 */
void chase_state_init(void); /* 0x0312a950 */
void chase_task(void); /* 0x0312a9f0 */
void af_word_038e9bb8_clear(void); /* 0x0312aa48 */
void af_chase_result_copy(uint8_t *output); /* 0x0312aafc */
void af_chase_block_snapshot(uint32_t *block); /* 0x0312ab88 */
void af_chase_request_fill_defaults(struct AfChaseRequest *request, uint8_t *region_a, uint8_t *region_b); /* 0x0312c2e4 */
void af_chase_priority_raise_flag(uint32_t value); /* 0x0312c3b0 */
int32_t operation_create_tracking_task(void); /* 0x03130bc8 */
void af_word_038e9bb8_clear_forward(void); /* 0x03130c58 */
uint32_t af_history_handoff(const struct AfChaseRequest *request); /* 0x03130c78 */
uint32_t af_unit_chase_block_fill(void *block); /* 0x03130ec0 */
void af_tracker_read_result(void *output); /* 0x03130f34 */
void af_tracker_submit_request(const void *block, void (*completion)(uint64_t, uint32_t)); /* 0x03130f48 */
uint32_t af_phase_all_areas_measured(void); /* 0x0313100c */
uint32_t af_phase_free_worker(void); /* 0x03131030 */
uint32_t af_phase_message_worker(const uint8_t *message); /* 0x0313106c */
void af_phase_coordinator_idle(void); /* 0x0313107c */
void af_phase_queue_post(uint16_t message_id, void *payload, uint32_t payload_size); /* 0x031310a8 */
void af_phase_reply_17da(void); /* 0x031310f0 */
void af_phase_reply_17db(void); /* 0x03131110 */
void af_phase_reply_17dc(void); /* 0x03131130 */
void af_phase_correlation_done(const uint8_t *result); /* 0x03131150 */
void af_phase_alternative_build_done(void); /* 0x03131198 */
void af_phase_record_build_done(void); /* 0x031311b8 */
void af_phase_reply_17df(void); /* 0x031311d8 */
void af_phase_reply_17de(void); /* 0x031311f8 */
void af_phase_reply_17dd(void); /* 0x03131218 */
void af_phase_done_copy_record(void); /* 0x03131238 */
void af_phase_log_stage(uint32_t stage); /* 0x03131258 */
void af_phase_finish_record_build(void); /* 0x03131298 */
void af_phase_delay_elapsed(void); /* 0x03131338 */
_Bool af_phase_build_ready_check(void); /* 0x03131354 */
void af_phase_post_record_build(void); /* 0x0313142c */
void af_phase_start_correlation(void); /* 0x031314dc */
void af_phase_dispatch_stages(void); /* 0x03131610 */
void af_phase_coordinator_task(void); /* 0x03131ba0 */
void af_result_fill_candidate(struct AfAreaCandidate *cand, const uint8_t *header, const void *src, int16_t adjusted_target, uint8_t type_code, uint32_t p4_0x5c, uint32_t p4_0x50); /* 0x03132440 */
void af_region_block_build(uint32_t setup_arg, const uint8_t *p4, struct AfRegionLayout *regions); /* 0x0313256c */
uint8_t af_region_overlap_bits(const void *box, const uint8_t *regions); /* 0x03132694 */
void af_result_build_candidate_list(struct AfResultRecord *rec, uint32_t frame_handle, const struct AfPhaseRequestTail *req, uint32_t lens_mode); /* 0x03132798 */
void af_phase_worker_handle_message(uint16_t msg_id, struct AfPhaseRequest *req); /* 0x03132954 */
void af_phase_sub0_task(void); /* 0x03133454 */
void af_phase_sub1_task(void); /* 0x0313349c */
uint32_t af_phase_send_request(uint16_t id, void *payload, uint32_t payload_size, uint32_t worker_selector); /* 0x031334e4 */
uint32_t af_phase_post_17e2(uint64_t done, const void *args, uint32_t worker); /* 0x031336f0 */
uint32_t af_phase_post_17e3(uint64_t done, const void *args, uint32_t worker); /* 0x03133728 */
uint32_t af_phase_post_17e4(uint64_t done, const void *args, uint32_t worker); /* 0x03133758 */
uint32_t af_phase_post_17e5(uint64_t done, const void *args, uint32_t worker); /* 0x03133790 */
void af_phase_post_17e6(void (*done)(void), const void *args, uint32_t worker); /* 0x031337c8 */
uint32_t af_phase_post_17e7(uint64_t done, const void *args, uint32_t worker); /* 0x03133808 */
void af_phase_post_copy_record(void (*done)(void), const uint64_t args[3], const uint64_t more[6], uint32_t worker); /* 0x03133840 */
uint32_t af_phase_post_17e9(uint64_t done, const void *args, uint32_t worker); /* 0x0313388c */
void af_phase_track_candidate(const struct AfFrameConfigHead *frame_config, const uint8_t *source, uint8_t *best, uint8_t *key, uint8_t candidate); /* 0x031338bc */
int16_t af_phase_median_target(const uint8_t *frame, const uint8_t *source); /* 0x031339e8 */
_Bool af_phase_ambiguous_areas(const uint8_t *frame, const uint8_t *source); /* 0x03133b04 */
void af_phase_slice_reset(struct AfPhaseSlice *slice); /* 0x03133c04 */
void af_phase_fit_minimum(const struct AfPhaseFitCfg *cfg, const uint32_t *p, uint32_t n, struct AfPhaseFitResult *out); /* 0x03133d08 */
int32_t af_phase_to_defocus(int32_t phase, int32_t lens_position, const struct AfDefocusTable *table); /* 0x0313487c */
void af_phase_prepass(const uint8_t *f, uint8_t *s, uint8_t *buffer); /* 0x03134e14 */
void af_phase_layout4(const uint8_t *f, uint8_t *s); /* 0x03135b38 */
void af_phase_layout5(const uint8_t *f, uint8_t *s, uint8_t *buffer); /* 0x03135fbc */
uint32_t af_phase_reliability_flags(const struct AfPhaseReliabilityCfg *cfg, const int32_t *phase_unused, const uint32_t *corr, const uint32_t *corr_b_unused, int32_t mode, uint32_t count, struct AfPhaseRecord *rec); /* 0x031362b4 */
void af_phase_frame_scratch_reset(uint8_t *buffer); /* 0x031366f8 */
void af_phase_slice_prepare(struct AfPhasePrepareArgs *args); /* 0x03136744 */
void af_phase_slice_process(struct AfPhaseProcessArgs *args); /* 0x031369a8 */
void af_phase_frame_stage(void *const *args_array); /* 0x0313868c */
void af_phase_request_slice_pointers(uint8_t *base, const uint32_t idx[3], struct af_phase_request_buffers *out); /* 0x03139604 */
int32_t af_bilinear_interpolate(const int32_t *p); /* 0x0313965c */
void af_geometry_difference_sums(const uint16_t entries[24], int32_t m[4]); /* 0x03139738 */
uint32_t af_frame_mode_column(uint32_t mode); /* 0x031397f8 */
int32_t af_grid_cell_center_offset(uint8_t i, uint8_t n, uint8_t step); /* 0x03139b78 */
uint8_t af_mode_cell_config_byte(uint32_t mode, int alt, int flag); /* 0x03139be4 */
uint32_t af_mode_cell_scaled_product(uint32_t mode, int alt, int flag, uint32_t index); /* 0x03139d64 */
uint32_t af_frame_mode_config_bit(uint32_t mode); /* 0x0313a078 */
uint16_t af_mode_scaled_config(uint32_t mode, uint32_t selector); /* 0x0313a0b0 */
uint8_t af_cell_stop_ramp_value(uint32_t x, uint32_t stop, int aperture_class); /* 0x0313a114 */
uint8_t af_mode_table_config_byte(uint32_t base_key, uint32_t a, uint32_t b, uint32_t c); /* 0x0313a224 */
void af_sub_step_tune_block(uint8_t *block, uint32_t sub_step, uint32_t cls, uint32_t group); /* 0x0313a270 */
uint8_t af_sub_step_value(uint32_t sub_step); /* 0x0313a388 */
void af_layout_from_table(uint32_t mode, int flag, uint32_t kind, const struct AfCropRequest *crop, uint16_t percent, const uint32_t limit_pair[2], const uint32_t extent_in[2], struct AfGridLayout *layout, uint32_t half_out[2]); /* 0x0313a418 */
uint32_t af_bilinear_key_lookup(int32_t x, int32_t y, int32_t flag); /* 0x0313a63c */
uint16_t af_mode_cell_scaled_halfword(uint32_t mode, int alt, int flag); /* 0x0313a7fc */
uint32_t af_frame_flag_4e_active(const uint8_t *frame); /* 0x0313aa18 */
int64_t af_sensor_line_mid_exposure_time(int64_t base, int16_t ev, uint32_t sensor_mode, const uint8_t *block); /* 0x0313aa70 */
uint32_t af_lens_table_interpolate(int16_t lens_code, int16_t level, uint32_t row, const uint8_t table_bytes[176]); /* 0x0313ab44 */
void af_polynomial_coefficients(int32_t position, int32_t out[15], uint32_t x, uint32_t y); /* 0x0313acc4 */
int16_t af_lens_range_for_code_request(uint32_t code, const uint32_t *request); /* 0x0313adb4 */
int64_t af_geometry_correlation(const uint16_t entries[24]); /* 0x0313adfc */
uint32_t af_cell_key_table_product(uint32_t field, const struct AfCellKeySelector *sel); /* 0x0313aeac */
void af_start_limits_from_drive_limits(const uint32_t *input, uint16_t *out); /* 0x0313b07c */
uint32_t af_aperture_class(uint32_t a, uint32_t b); /* 0x0313b278 */
uint8_t af_aperture_class_config_byte(uint32_t base, uint32_t a, uint32_t b, uint8_t offset); /* 0x0313b2cc */
void af_area_tunables_build(const uint8_t *frame, uint8_t *config); /* 0x0313b30c */
void af_request_geometry_init(uint32_t dst[8]); /* 0x0313bec0 */
_Bool af_request_geometry_valid(const struct af_request_geometry_block *block, uint32_t source_mode); /* 0x0313bee8 */
void af_capture_block_range_adjust(uint8_t *block); /* 0x0313c158 */
int16_t af_lens_value_to_code(uint32_t sensor_mode, int32_t value, int flag); /* 0x0313c1c0 */
void af_drive_window_limits(uint32_t limits[4], uint32_t info[7], const int32_t *window, uint32_t sensor_mode, uint32_t row, uint32_t code, int16_t level); /* 0x0313c34c */
void af_cell_frame_edge_scales(const int32_t *window, uint32_t sensor_mode, uint32_t row, uint32_t code, int16_t level, uint32_t balance_mode, int32_t scales[8], uint32_t info[11]); /* 0x0313c57c */
int32_t af_lens_table_polynomial(const uint8_t *window, uint32_t sensor_mode, uint32_t row, uint32_t code, uint32_t aux, int16_t level_floor, uint32_t drive_arg, int16_t level_in, int16_t level_ceiling, struct AfPolynomialInfo *info); /* 0x0313c988 */
void af_cell_polynomial_gain(const uint8_t *window, uint32_t sensor_mode, uint32_t row, uint32_t code, uint32_t aux, int16_t level_floor, uint32_t drive_arg, int16_t level_in, int16_t level_ceiling, struct AfPolynomialInfo *info); /* 0x0313cf88 */
int64_t af_value_percent_of_scale(uint32_t a, int16_t b, int64_t value); /* 0x0313d5d4 */
_Bool af_drive_range_is_empty(const struct af_drive_request_view *req, int kind); /* 0x0313d60c */
uint32_t af_drive_limit_by_config(uint32_t a, uint32_t b, uint32_t kind, uint32_t flag); /* 0x0313d6b4 */
void af_capture_timing_solve(const uint32_t request[0x12], struct AfCaptureTimingResult *out); /* 0x0313d738 */
void af_capture_block_fill(const uint8_t *in, uint8_t *out); /* 0x0313e648 */
void af_sensor_area_bounds(uint32_t first[2], uint32_t last[2], uint32_t mode); /* 0x0313e93c */
void af_grid_axis_cell_counts(uint32_t counts[2], uint32_t per_axis[2], const uint8_t *frame); /* 0x0313e998 */
void af_area_grid_layout(const struct AfFrameBlock *frame, uint8_t *config, void *result); /* 0x0313eb3c */
uint32_t af_cell_focus_limit_percent(const void *frame, const void *cell, uint32_t scale, uint32_t cell_class); /* 0x031411ac */
void af_phase_area_setup(struct AfAreaSetupArgs *args); /* 0x031414b0 */
uint32_t af_sensor_mode_mapped_class(uint32_t sensor_mode); /* 0x03144ce4 */
uint32_t af_mode_bit_flag(uint32_t sensor_mode); /* 0x03144d04 */
uint8_t af_config_bank_for_sensor_mode(uint32_t sensor_mode); /* 0x03144d14 */
_Bool af_record_uses_exposure_delay(const uint8_t *record); /* 0x03144d54 */
_Bool af_sensor_mode_flag(uint32_t sensor_mode); /* 0x03144d90 */
int32_t af_capture_mode_supported(uint32_t mode); /* 0x03144dcc */
void af_record_publish_done(void); /* 0x03144de0 */
uint8_t *af_next_ring_slot(void); /* 0x03144e00 */
uint8_t *af_latest_valid_record(void); /* 0x03144e70 */
void af_ring_reset(void); /* 0x03144f34 */
uint32_t af_area_setup_request_post(void (*completion)(void), void *frame, void *config, void *record_tail); /* 0x03144fa4 */
void af_phase_request_post(void (*completion)(void), void *block_a, void *config, void *staged_pointers, void *source_holder, void *record_tail); /* 0x03145004 */
void af_capture_block_compute(const void *input, void *out); /* 0x0314506c */
void af_start_limits_compute(const uint32_t input[6], uint16_t out[5]); /* 0x03145084 */
_Bool af_position_meets_aperture_threshold(int16_t pos, uint64_t lo, uint64_t hi_unused, uint32_t value, uint32_t source_mode); /* 0x031450b0 */
uint32_t af_request_geometry_reset(const void *block, uint32_t source_mode); /* 0x03145260 */
uint16_t af_result_ring_counter_now(void); /* 0x03145274 */
uint8_t *af_result_ring_slot_of_id(int32_t id); /* 0x03145288 */
uint32_t af_send_measure_request_message(uint64_t arg0, uint32_t arg1, uint32_t arg2, uint32_t arg3, uint32_t arg4, uint64_t arg5); /* 0x031452c4 */
uint32_t af_system_status_gate(void); /* 0x0314532c */
void af_lens_code_limits(uint32_t lens, uint32_t *min_code, uint32_t *max_code); /* 0x03145348 */
_Bool af_lens_aperture_range_allowed(uint32_t lens, uint32_t source_mode); /* 0x0314540c */
uint32_t af_lens_code_min_for_aperture(uint32_t lens, uint32_t mode); /* 0x0314577c */
uint32_t af_lens_code_max_for_aperture(uint32_t lens, uint32_t mode); /* 0x03145934 */
int32_t af_request_value_9948(uint16_t value_c2, uint32_t sensor_mode, int32_t extra); /* 0x03145aec */
int64_t af_time_plus_readout_offset(uint32_t base, int16_t value, uint32_t sensor_mode, const uint8_t *record); /* 0x03145b70 */
int64_t af_readout_time_ms(uint32_t time_ms, uint32_t factor_input, uint32_t sensor_mode); /* 0x03145ba8 */
int af_mode_drive_profile_index(uint32_t mode); /* 0x03145c5c */
uint32_t af_move_distance_limit(uint32_t mode, int16_t distance, uint32_t row, uint32_t input, uint32_t index); /* 0x03145ce8 */
uint32_t af_move_distance_request_abs(uint32_t a, int16_t target, uint32_t c, uint32_t d, uint8_t e); /* 0x03145ff0 */
void af_target_adjust_for_mode(uint32_t mode, int32_t zero_when_default, int16_t position, uint64_t unused, int16_t *target, uint32_t *key); /* 0x03146068 */
uint8_t af_size_bucket_center(uint32_t index); /* 0x03146210 */
int af_size_bucket_from_thresholds(uint32_t value); /* 0x03146230 */
uint8_t af_phase_find_area_index_for_cell(const uint8_t *header, const uint32_t origin[2], const uint32_t grid[2], uint8_t cell); /* 0x03146294 */
uint32_t af_source_type_code(uint32_t source_type); /* 0x03146330 */
uint8_t af_frame_kind_code(uint32_t frame); /* 0x0314634c */
void af_capture_block_finish(void *block); /* 0x03146370 */
uint32_t af_mode_for_index(uint32_t index); /* 0x03146384 */
void af_sensor_class_area_rect(uint32_t mode, struct af_area_rect *out); /* 0x031463b8 */
_Bool af_special_grid_mode_active(void); /* 0x031463f0 */
void af_lens_code_range_for_source(uint64_t lens, uint32_t code, int32_t source_mode, int32_t selector, int32_t flag, uint32_t *lo, uint32_t *hi); /* 0x0314643c */
uint32_t af_source_correction_flag(uint32_t source_type); /* 0x03146574 */
uint8_t af_mode_level_limit(uint32_t mode, int kind); /* 0x031465c4 */
void af_result_read_published(const struct AfResultRecord *record, int16_t *target, uint32_t *aux, uint32_t *frame); /* 0x031466a0 */
uint32_t af_task_conversion_workspace(void); /* 0x031466bc */
_Bool af_publish_convert(int16_t *target, uint32_t *aux, uint32_t *frame, uint32_t time, uint32_t next_counter); /* 0x03146730 */
int32_t af_ring_median_target(int32_t selector_a, uint32_t selector_b); /* 0x031469a0 */
uint32_t af_capture_request_word(uint32_t context_flag, const uint32_t *value, uint32_t mode); /* 0x03146e40 */
_Bool af_capture_request_word_is_known(uint32_t word); /* 0x03146eec */
_Bool af_sensor_mode_class_remapped(uint32_t sensor_mode); /* 0x03146f28 */
int32_t af_lens_value_to_code_abs(uint32_t sensor_mode, int32_t value); /* 0x03146f6c */
void af_frame_block_layout_finish(const struct AfLayoutEntry *a, const struct AfLayoutEntry *b, uint8_t *block); /* 0x03146f8c */
void af_capture_exposure_window(int flag, uint32_t kind, int16_t *rec); /* 0x03147350 */
int32_t af_request_value_b648(uint32_t frame, uint32_t index, const uint32_t *row); /* 0x031477ec */
void af_record_extrapolate_timing(const uint8_t *prev, uint8_t *record, uint32_t context); /* 0x031478cc */
void af_pre_header_publish_forward(const void *pre_header); /* 0x031479ac */
uint32_t af_range_limited_scale(uint32_t value, uint32_t stage_floor, uint32_t upper, uint32_t source_mode); /* 0x031479c0 */
uint32_t af_frame_block_bucket_enabled(const uint8_t *block, uint32_t context_flag); /* 0x03147a84 */
void af_records_exist_clear(void); /* 0x03147b4c */
uint32_t af_records_exist(void); /* 0x03147b60 */
void af_records_exist_set(void); /* 0x03147b74 */
void af_area_cell_set_apply_forward(const uint8_t *cells); /* 0x03147b9c */
uint32_t af_queue_post_17d3(void); /* 0x03147c94 */
uint16_t af_phase_tolerance_b(const uint8_t *frame, const uint8_t *config, const uint32_t *header); /* 0x03147cdc */
uint32_t af_source_kind_for_index(uint32_t index); /* 0x03147e64 */
void af_value_from_kind(uint8_t kind, int8_t a, int8_t b, int16_t *out_a, int16_t *out_b); /* 0x03147e80 */
uint8_t af_grid_area_count(const struct AfFrameBlock *frame, const void *config); /* 0x03147ef8 */
void af_grid_dimensions(const struct AfFrameBlock *frame, const void *config, struct AfGridDimensions *out); /* 0x03147f80 */
uint8_t af_default_area(const void *config, const struct AfSourceList *list); /* 0x03147ff0 */
uint16_t af_step_scale_for_config(uint32_t row, uint32_t code); /* 0x031480c4 */
int af_focus_drive_time_margin(const void *req, int mode, void *profile); /* 0x03148118 */
int32_t af_session_short_path_query(void); /* 0x03148240 */
uint32_t af_record_publish(uint8_t *record, void (*done)(void)); /* 0x031482f8 */
void af_publish_context_result_record(uint32_t context, uint32_t flag); /* 0x03148350 */
uint32_t af_result_measure_request(uint32_t context, uint32_t delta_a, uint32_t delta_b, uint8_t source_kind, void (*done)(uint8_t *)); /* 0x03148414 */
struct AfResultRecord *af_result_current(void); /* 0x03148a84 */
uint16_t af_next_sequence_number(void); /* 0x03148ad4 */
uint16_t af_result_group_counter(uint32_t enable); /* 0x03148b20 */
_Bool af_focus_target_within_commanded_step(const void *frame, int16_t position); /* 0x03148bb4 */
void af_subject_stage(const uint8_t *subject_block, uint8_t *header); /* 0x03148c0c */
void af_frame_block_build_layout(struct AfFrameBlock *block); /* 0x03148c90 */
uint32_t af_result_published_differs(void); /* 0x03148d84 */
void af_result_mark_whole_area_fallback(struct AfResultRecord *record, uint8_t reason); /* 0x03148dc8 */
uint32_t af_distance_ratio_score(const struct AfResultRecord *rec); /* 0x03148df4 */
uint8_t af_cell_to_area(const struct AfResultRecord *rec, uint32_t cell); /* 0x03148e4c */
void af_sort_targets_bitonic(struct SortEntry *entries, uint32_t lo, uint32_t hi); /* 0x03148ef4 */
uint8_t af_area_count_agreeing_candidates(const struct AfResultRecord *rec, int16_t target, uint32_t kind); /* 0x03149074 */
void af_area_flag_agreeing_candidates(const struct AfResultRecord *rec); /* 0x031491b4 */
int32_t af_extrapolate(int32_t velocity, int32_t accel, uint32_t dt); /* 0x031492c4 */
void af_area_flag_extra_bits(const struct AfResultRecord *rec); /* 0x03149414 */
void af_area_flag_target_within(const struct AfResultRecord *rec, int16_t reference, uint32_t window, uint32_t bit); /* 0x031494a8 */
void af_area_flag_previous_target_distance(const struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x03149548 */
_Bool af_results_agree_on_target(const struct AfResultRecord *rec, const struct AfResultRecord *prev, uint32_t threshold); /* 0x031495d0 */
int64_t af_interpolate_clamped(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x); /* 0x03149798 */
_Bool af_frame_group_pair_active(const uint8_t *record, const uint8_t *previous); /* 0x03149810 */
void af_result_defocus_from_pending(uint8_t *record); /* 0x03149844 */
_Bool af_record_kind_has_time(const uint8_t *record); /* 0x03149878 */
_Bool af_fit_subset_seen(uint8_t index, const uint8_t *sizes, const uint8_t *subsets); /* 0x031498b4 */
void af_fit_points_to_use(const uint8_t *records, const uint8_t *fit, uint8_t *points, uint8_t *changes); /* 0x03149948 */
uint32_t af_percent_table_lookup(int16_t value); /* 0x03149a50 */
void af_area_flag_touch_neighborhood(struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x03149adc */
struct AfResultRecord *af_result_ring_slot(int32_t id); /* 0x03149efc */
void af_sort_priority_list(uint8_t *pairs, uint32_t lo, uint32_t hi, uint32_t order); /* 0x03149f54 */
void af_result_ring_advance(void); /* 0x0314a140 */
struct AfResultRecord *af_result_work_slot(int32_t id); /* 0x0314a1b0 */
uint32_t af_lens_drive_time_estimate(uint32_t distance); /* 0x0314a21c */
_Bool af_candidate_step_jump(const struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x0314a338 */
void af_result_take_candidate_on_new_frame(struct AfResultRecord *record, const struct AfResultRecord *previous); /* 0x0314a4c8 */
void af_result_init_target_block(const uint8_t *rec_plus_4, uint8_t *out); /* 0x0314a5b8 */
void af_area_mark_middle_candidate(const struct AfResultRecord *rec); /* 0x0314a69c */
int32_t af_project_candidate_toward_target(const struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x0314a880 */
_Bool af_projection_within_range(const struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x0314a8ec */
_Bool af_candidate_step_jump_checked(const struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x0314a96c */
void af_result_choose_target(struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x0314ab48 */
int64_t af_target_velocity(uint32_t step_scale, int16_t va, uint32_t ta, int16_t vb, uint32_t tb); /* 0x0314aca0 */
int16_t af_target_from_distance_code(int32_t position, const uint8_t *rec_plus_4); /* 0x0314ad24 */
struct AfPhaseFit af_fit_target_trend(uint32_t count_arg, const struct AfTrendSample *samples, uint32_t degree, _Bool domain_arg); /* 0x0314ad7c */
int32_t af_focus_drive_time_us(uint16_t distance, const struct AfDriveProfile *p, const struct AfResultRecord *rec); /* 0x0314c0c0 */
void af_log_value(const char *tag, uint32_t value); /* 0x0314c42c */
uint8_t af_iris_config_byte(uint32_t index); /* 0x0314c44c */
void af_focus_drive_profile_load(struct AfDriveProfile *out, uint8_t kind, int second, uint16_t step_scale); /* 0x0314c490 */
uint32_t af_focus_drive_time_ms(const struct AfResultRecord *rec, int16_t distance); /* 0x0314cd20 */
void af_reason_motion_flags(const struct AfResultRecord *previous, uint8_t *reason_block); /* 0x0314d0c4 */
int16_t af_frame_convert_position(const uint32_t *ctx, int16_t position); /* 0x0314d1f0 */
uint8_t af_area_choose(const struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x0314d224 */
uint8_t af_lens_position_config_byte(const struct AfResultRecord *rec, int flag); /* 0x0314ddf8 */
int af_history_rebase_record(const struct AfResultRecord *rec, struct AfResultRecord *old, uint32_t *ctx, uint32_t slot); /* 0x0314dea4 */
uint32_t af_exposure_delay_for_kind(uint8_t source_kind, int16_t ev, uint8_t b9); /* 0x0314e1e0 */
void af_reason_flag_confirm_history(struct AfResultRecord *rec); /* 0x0314e93c */
void af_reason_flag_update(struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x0314ebdc */
void af_result_copy_to_work(void); /* 0x0314ee14 */
void af_result_ring_reset(void); /* 0x0314ee70 */
uint16_t af_result_ring_counter(void); /* 0x0314eee4 */
struct AfResultRecord *af_result_ring_slot_call(int32_t id); /* 0x0314eef0 */
uint8_t *af_result_ring_current_slot(void); /* 0x0314ef04 */
void af_pre_header_publish(const struct AfPreHeader *source); /* 0x0314ef8c */
void af_records_exist_store_zero(void); /* 0x0314efd0 */
uint32_t af_records_exist_get(void); /* 0x0314efdc */
void af_records_exist_store_one(void); /* 0x0314efe8 */
void af_area_cells_store_in_current_record(const uint8_t *cells); /* 0x0314f104 */
uint32_t af_exposure_delay_for_record(const struct AfResultRecord *rec, uint8_t b9); /* 0x0314f1f8 */
uint16_t af_target_to_distance_code(int16_t target, const uint8_t *record_plus_4); /* 0x0314f244 */
int af_extrapolate_target(uint8_t pass, const uint8_t *newer_plus4, int16_t newer_target, uint16_t dt_samples, const uint8_t *older_plus4, int16_t older_target, uint16_t dt_ahead, int16_t *out); /* 0x0314f290 */
_Bool af_prediction_stable(const struct AfResultRecord *rec, const struct AfResultRecord *prev, int16_t older_target, const uint8_t *older_plus4, int16_t newer_target, const uint8_t *newer_plus4, uint16_t dt_samples, uint16_t dt_ahead, uint32_t pass); /* 0x0314f3a8 */
_Bool af_target_on_code_grid(int16_t target, const uint8_t *rec_plus_4, int pass); /* 0x0314f670 */
uint32_t af_predicted_target_consistency(const struct AfResultRecord *rec, const struct AfResultRecord *prev, int16_t older_target, const uint8_t *older_plus4, int16_t newer_target, const uint8_t *newer_plus4, uint16_t dt_samples, uint16_t dt_ahead, uint32_t pass); /* 0x0314f6d0 */
void af_result_candidate_target(struct AfResultRecord *rec, const struct AfResultRecord *prev, uint8_t area, int update_phase); /* 0x0314f800 */
void af_area_predict_target_classes(const struct AfResultRecord *rec, const struct AfResultRecord *ref, uint32_t pending_kind); /* 0x0315089c */
void af_target_clamp_to_limits(struct AfResultRecord *rec); /* 0x03150d1c */
void af_target_slew_limit(struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x03150d94 */
void af_result_finalize(struct AfResultRecord *rec, const struct AfResultRecord *prev); /* 0x03150f14 */
uint8_t *af_pre_header_buffer(void); /* 0x03151754 */
uint32_t af_ring_next_id(void); /* 0x03151760 */
void af_phase_store_whole_record(const struct AfResultRecord *const *args); /* 0x03151774 */
uint32_t af_frame_time_history_get(int32_t index); /* 0x031517dc */
int32_t af_frame_time_estimate(const struct AfResultRecord *rec, uint8_t aux); /* 0x03151838 */
void af_result_prepare_timing(struct AfResultRecord *rec); /* 0x0315188c */
int32_t af_result_expected_time(const struct AfResultRecord *rec, const struct AfResultRecord *prev, uint8_t aux); /* 0x03151904 */
void af_result_evaluate(struct AfResultRecord *rec, struct AfResultRecord *prev); /* 0x03151a10 */
void af_result_predict_lens_drive(struct AfResultRecord *rec, uint32_t base_time, const struct AfPhaseFit *fit); /* 0x03153eac */
void af_result_refine_timing(struct AfResultRecord *rec, const struct AfPhaseFit *fit); /* 0x031548e0 */
_Bool af_result_fit_target_trend(struct AfResultRecord *rec); /* 0x031549bc */
int32_t create_work_dispatch_task(void); /* 0x03159ac4 */
void af_module_04bce428_init(void); /* 0x03159b3c */
void af_module_04bce428_start(void); /* 0x03159c60 */
void create_moveis_task(void); /* 0x0315a108 */
void af_word_04ba28e4_set_one(void); /* 0x0315a180 */
void af_flag_04ba28e4_set(void); /* 0x0315a1f8 */
void af_module_04c05668_init(void); /* 0x0315c144 */
void af_module_04c05668_start(void); /* 0x0315c188 */
int32_t af_timing_scale_forward(uint32_t a, int16_t b, uint32_t c, uint32_t d); /* 0x0315c430 */
uint32_t af_timing_pair_forward(uint64_t a, int flag, uint64_t c, uint64_t d); /* 0x0315c620 */
int32_t set_state_8_and_post_1615(void); /* 0x0315cbe4 */
uint32_t signal_event_12_and_get_state(void); /* 0x0315cf20 */
int32_t af_timing_offset_lookup_a(uint32_t a, uint32_t c, uint32_t d); /* 0x03161244 */
int32_t af_timing_offset_lookup_b(uint32_t a, uint32_t c, uint32_t d); /* 0x031612f0 */
int32_t af_timing_mode_offset(int32_t mode, uint32_t variant); /* 0x03163fa0 */
int32_t af_event_queue_4b_post(uint16_t event, uint64_t payload, uint32_t size); /* 0x03164024 */
uint32_t af_timing_config_sum(void); /* 0x03164298 */
_Bool af_timing_difference_split(int32_t mode, uint32_t variant, uint32_t *lead, uint32_t *lag); /* 0x031642d4 */
int32_t af_timing_scale_select(uint32_t a, int16_t b, uint32_t c, uint32_t d); /* 0x031645ac */
void subjdc_state_reset(void); /* 0x03165528 */
void subjdc_task_entry(void); /* 0x03165548 */
void af_schedule_table_init(void); /* 0x03166910 */
_Bool af_schedule_gate(void); /* 0x03166958 */
uint8_t *af_schedule_slot_for(uint32_t a, uint32_t b); /* 0x03166980 */
void af_subject_step_ab48(void); /* 0x03166cec */
void af_subject_stop_noop(void); /* 0x03166d48 */
uint32_t af_schedule_kind_active(uint8_t kind, uint32_t value); /* 0x03167674 */
uint32_t af_subjdc_send_message(uint16_t id, void *payload, uint32_t payload_size); /* 0x031676d4 */
int32_t subjdc_state_fec(void); /* 0x03167750 */
void af_subject_status_get(uint64_t *out); /* 0x0316775c */
int32_t subjdc_state_08(void); /* 0x031677b8 */
int32_t subjdc_state_0c(void); /* 0x031677d0 */
int32_t subjdc_state_10(void); /* 0x03167800 */
int32_t subjdc_state_14(void); /* 0x0316780c */
int32_t subjdc_state_18(void); /* 0x03167818 */
void af_subject_kind_flags_clear(void); /* 0x03167864 */
void af_subject_step_b6ec(void); /* 0x03167890 */
void af_schedule_mark_kind_bit(uint8_t kind, uint32_t bit); /* 0x03167970 */
void af_schedule_slots_init(void *entries, uint8_t count); /* 0x03167ad8 */
uint8_t find_slot_with_state(const uint32_t *table, uint8_t limit, uint32_t state); /* 0x03167b18 */
uint32_t af_schedule_claim_slot(struct AfScheduleSlot *table, uint8_t limit, uint8_t kind, uint32_t value); /* 0x03167b54 */
uint8_t set_slot_state_to_3_if_found(uint8_t *table, uint8_t limit); /* 0x03167d2c */
uint8_t af_schedule_find_free_slot(const void *table, uint8_t limit); /* 0x03167dd8 */
uint8_t find_slot_with_state_2(const void *table, uint8_t limit); /* 0x03167df0 */
void af_subject_buffer_pair_register(uint64_t first, uint32_t first_size, uint64_t second, uint32_t second_size); /* 0x03167e98 */
uint32_t subjdc_receive_and_handle(void); /* 0x0316827c */
void af_subject_buffers_init(void); /* 0x03168d70 */
void af_subject_block_init(void); /* 0x03168dfc */
uint32_t af_model_schedule(void); /* 0x03168f18 */
void af_subject_modules_start(void); /* 0x03169850 */
void af_subject_modules_stop(void); /* 0x0316986c */
void af_subject_step_dbbc(void); /* 0x03169d60 */
uint32_t af_subject_frame_post(uint32_t frame); /* 0x03169da4 */
uint32_t af_subjdc_send_request_19e3(const uint64_t request[11], uint64_t argument); /* 0x0316a394 */
void af_subjdc_send_19eb(uint64_t value); /* 0x0316a460 */
void af_subjsubhist_claim_owner_status(uintptr_t token); /* 0x0316a484 */
uint32_t af_history_export_forward(const void *request, void *header, void *records); /* 0x0316a4a4 */
void af_subjdc_send_19e5(uint64_t value); /* 0x0316a4e0 */
void af_subjdc_send_19e6(const struct AfSubjdcPayload19e6 *source); /* 0x0316a504 */
void af_subjdc_send_19e7(uint64_t first, uint64_t second); /* 0x0316a534 */
void af_subjdc_send_19e8(uint64_t value); /* 0x0316a55c */
void af_subjdc_send_19e9(void); /* 0x0316a580 */
uint32_t af_subjdc_busy(void); /* 0x0316a5a0 */
uint32_t af_subject_tasks_create(void); /* 0x0316a5b4 */
uint32_t af_history_selection_aux_forward(void); /* 0x0316a648 */
void af_subject_start_forward(void); /* 0x0316a65c */
void af_subject_stop_forward(void); /* 0x0316a678 */
void af_subject_buffers_refresh(uint64_t arg0, uint32_t arg1, uint64_t arg2, uint32_t arg3); /* 0x0316a694 */
void af_subject_workspace_slot(uint8_t slot, uint8_t **out); /* 0x0316a6b0 */
int32_t af_region_conflict_winner(uint32_t lookup_id); /* 0x0316a724 */
void af_region_lookup_fill(uint64_t flags, uint32_t value, uint8_t block[0x118], uint32_t arg3); /* 0x0316a738 */
void af_subjdc_send_19f5(uint32_t value, const void *pointer); /* 0x0316a74c */
uint32_t af_region_lookup_prepare(uint32_t setup_arg, uint8_t request[0x18]); /* 0x0316a784 */
uint32_t af_region_history_request(void *info_block); /* 0x0316a798 */
uint32_t af_move_mode_resolve(void); /* 0x0316a7ac */
uint32_t subject_task_ready(void); /* 0x0316a804 */
uint64_t af_phase_alternative_build(void (*callback)(uint64_t), uint64_t argument); /* 0x0316a818 */
void af_subject_status_fill(uint64_t *status); /* 0x0316a874 */
void af_class_hysteresis_adjust(int16_t delta); /* 0x0316a88c */
void subjsub_task(void); /* 0x0316a8c0 */
void af_subject_decoder_context_reset(void); /* 0x0316a9cc */
void af_subject_selection_context_reset(void); /* 0x0316a9f0 */
int32_t af_subject_stop_hook_a(void); /* 0x0316aa14 */
uint32_t af_history_export_candidates_forward(const void *request, void *header, void *records); /* 0x0316aa1c */
void af_class_filter_reset_state(void); /* 0x0316aa30 */
void af_class_filter_reset(void); /* 0x0316aac4 */
int32_t af_subject_state_reset(void); /* 0x0316aaf4 */
struct AfClassHistoryEntry *af_class_history_entry(uint8_t age); /* 0x0316ab10 */
uint32_t af_class_filter_update(const void *scores, uint32_t score_bytes); /* 0x0316ab88 */
void af_class_filter_penalize_missing_frame(void); /* 0x0316b098 */
uint32_t af_subjsub_task_create(void); /* 0x0316b0f4 */
uint32_t af_subject_start(void); /* 0x0316b178 */
void af_subject_decoder_context_reset_tail(void); /* 0x0316b1ac */
uint32_t af_subject_stop(void); /* 0x0316b1c0 */
uint32_t af_subjsubhist_task_create(void); /* 0x0316b1f4 */
void af_subjsub_send_decode_request(uint64_t completion, const uint64_t block_a[3], const uint64_t block_b[13]); /* 0x0316b278 */
void af_subjsub_send_select_request(uint64_t completion, const uint64_t request[11], const uint64_t context[13]); /* 0x0316b314 */
uint32_t af_history_export_dispatch(const void *request, void *header, void *records); /* 0x0316b3d0 */
void af_classifier_build_input_forward(const void *input, void *out); /* 0x0316b3e4 */
void af_class_filter_snapshot(uint8_t *result); /* 0x0316b40c */
void af_subjsub_send_reset_request(uint32_t argument); /* 0x0316b498 */
uint32_t af_subject_slot_to_mode(uint32_t slot); /* 0x0316b504 */
void af_subject_candidates_collect_dispatch(uint64_t flags, uint32_t value, uint8_t block[0x118], uint32_t arg3); /* 0x0316b524 */
uint32_t af_subject_class_mask_build_dispatch(uint32_t setup_arg, uint8_t request[0x18]); /* 0x0316b54c */
uint32_t af_subjsub_send_history_request(const struct AfSubjsubHistoryRequest *request); /* 0x0316b564 */
uint32_t af_alternate_subject_mode_forward(void); /* 0x0316b5f0 */
void af_subjdc_forward_callback(void (*callback)(uint32_t)); /* 0x0316b604 */
void af_subject_queue_select_request_forward(const void *request); /* 0x0316b618 */
uint32_t af_history_read_selection_aux_forward(void); /* 0x0316b654 */
float af_detector_read_fp16(uint8_t channel, const uint16_t *tensor, int32_t row, int32_t col, uint8_t anchor, const int32_t dims[2]); /* 0x0316b668 */
_Bool af_type_codes_compatible_for_mode(uint32_t first_code, uint32_t second_code, uint32_t mode_code); /* 0x0316b6a0 */
_Bool af_boxes_overlap(const struct AfSubjectRecord *first, const struct AfSubjectRecord *second); /* 0x0316b710 */
_Bool af_boxes_iou_exceeds(int32_t *iou, const struct AfSubjectRecord *first, const struct AfSubjectRecord *second, int32_t threshold); /* 0x0316b780 */
_Bool af_class_mask_matches_mode(uint16_t mask, uint32_t mode); /* 0x0316b810 */
void af_geometry_score(uint32_t *squared_center_distance, uint32_t *area_ratio_percent, const struct AfClassGeometryRecord *left_geometry, const struct AfClassGeometryRecord *right_geometry); /* 0x0316b8ec */
void af_swap_store_entries(struct AfStoreEntry *first, struct AfStoreEntry *second, struct AfSortKey *first_key, struct AfSortKey *second_key); /* 0x0316b984 */
uint16_t af_collect_overlapping_classes(int32_t *best_iou, uint8_t *count, const struct AfGroupSlot *entry, const struct AfSubjectRecord *record); /* 0x0316b9f8 */
uint8_t af_classify_record_against_entry(const struct AfGroupSlot *entry, const struct AfSubjectRecord *record, uint8_t value); /* 0x0316bb20 */
uint32_t af_class_distance_threshold(uint8_t unknown_lookup_dimension, uint8_t class_bit_index, uint32_t unknown_selector); /* 0x0316bc9c */
_Bool af_match_priority_class_geometry(struct AfClassMatchResult *slot, const struct AfGroupSlot *entry_a, const struct AfGroupSlot *entry_b, uint8_t history_index, uint8_t group_index, uint32_t selector); /* 0x0316c030 */
uint32_t af_class_mask_for_subject_slots(const uint64_t *slots); /* 0x0316c200 */
void af_entry_set_class_record(struct AfGroupSlot *slot, const struct AfSubjectRecord *record, uint8_t value); /* 0x0316c268 */
void af_store_move_token_to_front(struct AfStore *store, uint32_t token); /* 0x0316c2c4 */
void af_history_commit_done(void); /* 0x0316c3a0 */
void af_subjsub_set_mode_word(uint64_t unused, uint32_t value); /* 0x0316c3bc */
void af_log_group_result(const struct AfGroupResult *result); /* 0x0316c3e0 */
void af_store_sort_by_distance(struct AfStore *store, const uint16_t point[2]); /* 0x0316c558 */
void af_group_insert_record(struct AfGroupSet *set, uint16_t *group_count, const struct AfSubjectRecord *record, uint16_t group_index, uint8_t value, int32_t mode); /* 0x0316c67c */
void af_group_redistribute_classes(struct AfGroupSet *set, uint32_t anchor_class, uint16_t group_index, uint16_t first_target, int32_t mode); /* 0x0316cae4 */
void af_decoder_context_init(struct AfDecoderContext *context); /* 0x0316cd78 */
void af_reset_selection_state(void); /* 0x0316cdb0 */
void af_subject_noop_hook(void); /* 0x0316cdec */
int32_t af_detector_decode(const void *request_block, const uint8_t *payload, uint8_t *context); /* 0x0316cdf0 */
uint64_t af_class_to_subject_bit(uint32_t class_index); /* 0x0316d3d8 */
void af_clear_selection_workspace(struct AfGroupSet *workspace); /* 0x0316d404 */
void af_select_mode_variant(uint32_t *variant, uint64_t subject_slots); /* 0x0316d44c */
_Bool af_target_allowed(const struct AfTargetState *state, uint32_t selected_token); /* 0x0316d484 */
void af_group_merge_candidates(struct AfGroupSet *set, const struct AfSubjectRecord *candidates, uint16_t count, int32_t mode); /* 0x0316d760 */
void af_group_enforce_min_box_size(struct AfGroupSet *set); /* 0x0316ddf0 */
void af_history_push_frame(struct AfTrackingHistory *history, const struct AfGroupSet *workspace, uint32_t allowed, uint32_t mode, const struct AfSelectionCandidate *candidate); /* 0x0316df5c */
void af_association(void *history_buffer, uint32_t mode, uint32_t selected_mode); /* 0x0316e3e4 */
void af_history_merge_single_part_groups(struct AfTrackingHistory *history); /* 0x0316ed6c */
void af_group_build_from_history(struct AfGroupSelection *result, const struct AfTrackingHistory *history, uint32_t request_mode); /* 0x0316f274 */
void af_group_select_target(struct AfGroupSelection *result, struct AfTrackingHistory *history, volatile uint32_t *selected_token, struct AfChaseTarget *chase, const struct AfSelectionCandidate *candidate, uint32_t mode, const uint64_t request[11], _Bool allowed); /* 0x0316f528 */
void af_selection_output_copy(uint16_t *count, uint8_t groups[0x1540], uint8_t block_58[0x58], uint32_t *word_1608, uint8_t block_68[0x68], uint32_t *word_1610); /* 0x031710d8 */
uint32_t af_history_status(void); /* 0x03171170 */
void af_subject_set_pending_value(int32_t value); /* 0x0317117c */
void af_subject_queue_select_request(const struct af_subject_request_view *request); /* 0x031711bc */
int af_subject_pipeline_busy(void); /* 0x0317123c */
void af_subject_run_when_idle(void (*callback)(void)); /* 0x031712ac */
int af_history_selection_active(void); /* 0x031712f8 */
uint32_t af_classifier_build_input(const struct AfClassifierInput *input, _Float16 *output); /* 0x0317131c */
uint32_t af_class_pick_best(const _Float16 *scores, uint32_t score_bytes, uint8_t *best_class, uint8_t *best_score); /* 0x03171438 */
uint8_t af_class_config_byte(uint8_t class_index); /* 0x0317151c */
uint32_t af_subject_mode_class_bits(uint32_t subject_slot, uint32_t mode); /* 0x0317154c */
void af_history_notify(int32_t argument); /* 0x031715ac */
uint32_t af_history_choose_write_slot(void); /* 0x031715d8 */
void af_history_group_track_update(struct AfHistorySlot *ring, uint64_t change_mask, int chase); /* 0x031716f8 */
void af_history_commit_slot(const uint64_t request_snapshot[11]); /* 0x03172b00 */
void af_history_handoff_done(void); /* 0x03172bb0 */
struct AfHistorySlot *af_history_acquire_published_slot(void); /* 0x03172bcc */
int32_t af_subject_stop_hook_b(void); /* 0x03172c60 */
void af_send_history_commit_request(uint64_t completion_callback); /* 0x03172c68 */
void af_send_history_candidates_request(const uint64_t payload_in[16]); /* 0x03172cbc */
void af_reset_history_ring_state(void); /* 0x03172d4c */
uint64_t af_history_init(void); /* 0x03172d9c */
uint32_t af_history_export_candidates(const struct AfCandidateExportRequest *request, struct AfCandidateExportHeader *header, struct AfCandidateExportRecord *records); /* 0x03172e04 */
uint8_t af_alternate_subject_mode(void); /* 0x0317305c */
uint32_t af_build_subject_class_mask(uint64_t subject_slots, struct AfSubjectClassMask *result, uint32_t mode); /* 0x0317307c */
void af_collect_subject_candidates(uint64_t selected_subject_slots, uint32_t requested_mode, struct AfSubjectCandidateList *result, uint32_t mode); /* 0x03173174 */
void af_history_hold(void); /* 0x031733b4 */
void af_history_update_handler(const uintptr_t *payload); /* 0x031733d4 */
void subjsubhist_task(void); /* 0x03173760 */
uint64_t af_history_claim_notify_hook(uintptr_t hook); /* 0x031738f4 */
_Bool af_history_busy_word(void); /* 0x0317394c */
void af_history_rebuild_begin(void); /* 0x03173968 */
void af_history_seed_from_detections(const uint8_t *request); /* 0x03173988 */
uint32_t af_history_read_selection_aux(void); /* 0x03173c10 */
uint32_t af_directaf_create(void); /* 0x03173c5c */
void af_directaf_reset_forward(void); /* 0x03173cdc */
void af_directaf_send_record(const void *record); /* 0x03173cf4 */
void af_directaf_set_completion_callback(uintptr_t callback); /* 0x03173d24 */
uint32_t af_lens_target_blocked_word(void); /* 0x03173d48 */
int directaf_position_at_time(uint32_t time, uint32_t key, uint32_t flag); /* 0x03173d5c */
_Bool af_directaf_record_flag_4e82(void); /* 0x03173dbc */
uint8_t directaf_latency_forward(void); /* 0x03173de0 */
uint32_t af_directaf_enabled(void); /* 0x03173df4 */
void af_directaf_timer_start(uint8_t period); /* 0x03173e20 */
void af_directaf_timer_stop(void); /* 0x03173e64 */
uint32_t af_directaf_reset(void); /* 0x03173e90 */
void directaf_record_at_time(uint32_t time, struct DirectafRecord *out); /* 0x03173ed0 */
int directaf_interpolate_position(uint32_t time, uint32_t key, uint32_t flag, const struct DirectafRecord *rec); /* 0x03173fa4 */
void af_directaf_step(void); /* 0x0317408c */
void af_directaf_task(void); /* 0x03174244 */
uint8_t directaf_latency(void); /* 0x031746bc */
uint32_t af_directaf_post_message(uint16_t message_id, const void *payload, uint32_t payload_size); /* 0x03174708 */
void af_directaf_send_stop(void); /* 0x0317476c */
void af_directaf_send_reset(void); /* 0x0317479c */
uint32_t af_lens_target_blocked_word_read(void); /* 0x031747bc */
void redeye_task(void); /* 0x031747fc */
int32_t create_redeye_task(void); /* 0x03175288 */
int32_t redeye_task_start_hang_on_failure(void); /* 0x03175308 */
void reset_redeye_record_list(struct redeye_record_list *list); /* 0x03175324 */
uint8_t *redeye_record_at(const struct redeye_record_list *list, int32_t index); /* 0x0317532c */
void append_redeye_record(struct redeye_record_list *list, const void *record); /* 0x03175354 */
void compact_redeye_records(struct redeye_record_list *list); /* 0x031753b0 */
int32_t copy_redeye_record_list(const struct redeye_record_list *source, struct redeye_record_list *destination); /* 0x03175450 */
void sample_rotated_redeye_yuv(const uint8_t *input, int32_t width, int32_t height, int16_t angle, int16_t scale, int32_t center_x, int32_t center_y, int32_t output_width, int32_t output_height, uint8_t *output); /* 0x031754b4 */
void dispatch_redeye_image_filter(const struct redeye_image *image, int16_t angle, int16_t scale, int32_t x, int32_t y, int32_t output_width, int32_t output_height, const struct redeye_image *output); /* 0x03175cdc */
int32_t redeye_find_faces(void *unused, void *destination, void *observations, void *history, uint32_t reserved0, uint32_t reserved1, uint32_t reserved2, uint32_t reserved3, uint32_t reserved4, uint32_t reserved5, const void *faces); /* 0x03176888 */
void refine_redeye_pair_positions(const struct redeye_image *image, struct redeye_record_list *pairs, struct RedeyeFilterContext *context, uint64_t options); /* 0x031768ec */
void filter_redeye_pair_geometry(struct redeye_record_list *list); /* 0x03176d0c */
void recover_missing_redeye_pair(const struct redeye_image *image, struct redeye_record_list *pairs, struct RedeyeFilterContext *context, uint64_t options); /* 0x03176ee8 */
uint32_t redeye_dark_pixel_density(const struct redeye_image *image, int32_t histogram[256], int32_t selection); /* 0x03177238 */
void filter_redeye_pair_samples(const struct redeye_image *image, struct redeye_record_list *list, struct RedeyeFilterContext *context); /* 0x0317744c */
void redeye_find_peak(void *work, void *faces_area, void *peak_out, uint64_t options); /* 0x03177584 */
void remove_duplicate_redeye_candidates(struct redeye_record_list *list); /* 0x0317766c */
void remove_nearby_redeye_candidates(void *list, int32_t radius); /* 0x03177738 */
void accumulate_redeye_candidate_scores(void *list); /* 0x031778d8 */
void filter_redeye_candidates(struct redeye_record_list *list, const void *unused_image, int32_t radius); /* 0x03177a14 */
uint32_t measure_redeye_gradient_alignment(const uint8_t *pixels, int32_t width, int32_t height, int32_t x, int32_t y, int32_t component, uint32_t orientation); /* 0x03177a64 */
void redeye_find_candidates(void *work, void *destination, void *context, uint32_t unused3, uint32_t unused4, uint32_t options, uint32_t unused6, uint32_t unused7, void *packed_candidates, void *packed_parts); /* 0x03178020 */
void search_redeye_local_candidates(const struct redeye_image *image, struct redeye_record_list *destination, int32_t input_scale, uint64_t unused_options); /* 0x0317a0d0 */
void convert_redeye_chroma_score(const struct redeye_image *source, const struct redeye_image *destination); /* 0x0317bdd0 */
void dilate_redeye_mask_square(struct redeye_image *image, struct redeye_image *work); /* 0x0317be94 */
void erode_redeye_mask_square(struct redeye_image *image, struct redeye_image *work); /* 0x0317bfc0 */
void dilate_redeye_mask_cross(struct redeye_image *image, struct redeye_image *work); /* 0x0317c0ec */
void erode_redeye_mask_cross(struct redeye_image *image, struct redeye_image *work); /* 0x0317c1fc */
int32_t redeye_intervals_touch(uint8_t first_left, uint8_t first_right, uint8_t second_left, uint8_t second_right); /* 0x0317c30c */
int32_t redeye_endpoints_within(uint8_t first, uint8_t second, uint8_t low, uint8_t high); /* 0x0317c348 */
void fill_redeye_fork_gaps(struct redeye_image *image, struct redeye_image *work, void *workspace); /* 0x0317c38c */
void fill_redeye_mask_rows(struct redeye_image *image, struct redeye_image *work); /* 0x0317cab0 */
void fill_redeye_mask_columns(struct redeye_image *image, struct redeye_image *work); /* 0x0317cc38 */
void retain_redeye_center_component(struct redeye_image *image, struct redeye_image *work); /* 0x0317cdd4 */
void build_redeye_binary_masks(struct redeye_image *mask, const struct redeye_image *color, struct redeye_image *basis, struct redeye_image *work, struct redeye_image *unused, int32_t histogram[256], void *components); /* 0x0317d4d4 */
uint32_t count_redeye_mask_pixels(const struct redeye_image *mask); /* 0x0317d800 */
void refine_redeye_binary_mask(struct redeye_image *mask, const struct redeye_image *color, struct redeye_image *temporary, struct redeye_image *work, struct redeye_image *basis, int32_t histogram[256], void *components); /* 0x0317d864 */
void soften_redeye_mask(struct redeye_image *mask, const struct redeye_image *color, const struct redeye_image *basis, int32_t distance); /* 0x0317d9e0 */
void compute_redeye_edit_gains(const struct redeye_image *image, struct redeye_mask_edit *edit, int32_t luma[256], int32_t chroma[256]); /* 0x0317dbe4 */
void build_redeye_edit_mask(const struct redeye_image *image, struct redeye_mask_edit *edit, int32_t distance, struct redeye_edit_mask_context *context); /* 0x0317ddec */
void redeye_edit_info(uint64_t param_1, int64_t param_2, int64_t param_3, uint64_t param_4, uint64_t param_5); /* 0x0317dee0 */
void redeye_edit_redeyes(int32_t *param_1, int64_t param_2, int32_t param_3, uint64_t param_4, int16_t param_5); /* 0x0317e194 */
void redeye_finish_faces(void *faces_area, void *param_block, uint32_t budget); /* 0x0317e6ac */
int32_t redeye_angle_sine(int32_t angle); /* 0x0317e924 */
int32_t redeye_angle_cosine(int32_t angle); /* 0x0317ec20 */
uint32_t face_angle_sine(int32_t angle); /* 0x0317ec38 */
uint32_t face_angle_cosine(int32_t angle); /* 0x0317eca4 */
uint32_t redeye_param_init(void *arena, void *setup); /* 0x0317ed10 */
uint32_t feature_pose_prepare_primary_buffer(void *arena, void *setup); /* 0x0317ed8c */
uint32_t feature_pose_prepare_secondary_buffer(void *arena, void *setup); /* 0x0317eda8 */
uint32_t feature_pose_prepare_stage_buffers(void *arena, void *setup); /* 0x0317edc4 */
uint32_t feature_pose_prepare_pyramid_buffers(void *arena, void *setup); /* 0x0317ee3c */
int32_t af_box_convert(const uint16_t box[4], uint32_t selector, uint32_t mode, uint16_t result[4], uint32_t *aux); /* 0x0317f0dc */
int32_t af_box_convert_mode1(const uint16_t box[4], uint32_t selector, uint16_t result[4], uint32_t *aux); /* 0x0317f490 */
int32_t af_box_convert_mode0(const uint16_t box[4], uint32_t selector, uint16_t result[4], uint32_t *aux); /* 0x0317f4b0 */
void af_box_reference_and_detection_reset(void); /* 0x0317f838 */
void af_box_reference_clear(void); /* 0x0317f878 */
void af_box_reference_read(uint32_t selector, int32_t mode, uint32_t *out_point, uint64_t *out_box, uint32_t *out_index); /* 0x0317f968 */
_Bool af_box_matches_reference(const uint16_t point[2], const uint16_t reference[4], uint32_t count, const uint16_t box[4], int32_t strict); /* 0x0317fa64 */
void af_box_scale_around_center(const uint16_t point[2], const uint16_t box[4], uint16_t out[4], uint32_t percent); /* 0x0317fbe8 */
int32_t af_detection_size_convert(int32_t v); /* 0x03186658 */
int32_t af_detection_x_convert(int32_t v); /* 0x03186680 */
int32_t af_detection_y_convert(int32_t v); /* 0x031866b0 */
int32_t af_detection_module_run(uint32_t id, uint32_t unused_param, const uint8_t *request, uint8_t *work); /* 0x03188428 */
int32_t af_detection_records_collect(uint16_t selector, uint32_t options, uint16_t capacity, uint8_t *work, uint16_t *count); /* 0x03188b58 */
void af_detection_key_swap(uint8_t *candidate_a, uint8_t *candidate_b, uint8_t *key_a, uint8_t *key_b); /* 0x03189db4 */
void af_detection_candidates_sort(struct af_detection_candidate_list *cur, const uint16_t input[2], const uint8_t *settings); /* 0x0318cde0 */
int32_t af_detection_find_tracked_candidate(const struct af_detection_candidate_list *current, uint8_t track_entry, uint8_t track_age, uint8_t *found_index); /* 0x0318cf5c */
void af_detection_move_candidate_to_front(uint32_t id, struct af_detection_candidate_list *current, uint8_t index); /* 0x0318cfc8 */
void af_detection_keep_tracked_first(uint32_t id, struct af_detection_candidate_list *cur, uint8_t *ws); /* 0x0318d06c */
int32_t af_detection_candidate_outside_request(const struct af_detection_box *candidate, const struct af_detection_request_geometry *request, const struct af_detection_region_scale *scale_block); /* 0x0318da48 */
int32_t af_detection_region_acceptance_test(uint32_t mode, uint32_t index, const uint8_t *subrecord, const void *request, struct af_detection_box *scratch, const uint8_t *limits, uint32_t class_flag, const void *block, const uint8_t *settings, const uint8_t *base_table); /* 0x0318db94 */
void af_detection_subrecord_apply_adjustment(const uint8_t *adjusted_box, const uint8_t *source, uint8_t *destination); /* 0x0318df64 */
void af_detection_list_filter_accepted(uint32_t id, uint32_t aux, const void *request, const struct af_detection_candidate_list *source, struct af_detection_candidate_list *destination, const uint8_t *table, const void *block, const void *settings, const void *base_table); /* 0x0318e000 */
void af_detection_result_rescale_and_clip(const uint16_t *source_factors, const uint16_t *target_factors, struct af_detection_result_entry *result); /* 0x0318e194 */
void af_detection_result_transform(uint32_t id, const uint8_t *request, const uint8_t *sub_record, struct af_detection_result_entry *result); /* 0x0318e2e8 */
void af_detection_build_result_list(uint32_t id, const void *request, const struct af_detection_candidate_list *cur, struct af_detection_result_list *work); /* 0x0318e498 */
uint32_t af_detection_follow_candidate_links(const uint16_t start[2], const uint8_t *workspace, const int32_t *match_key); /* 0x0318ed8c */
_Bool af_detection_key_is_set(uint32_t key_a, uint32_t key_b); /* 0x0318ee24 */
_Bool af_detection_keys_are_sentinel(uint32_t key_a, uint32_t key_b); /* 0x0318ee34 */
uint32_t af_detection_find_frame_for_key(const struct af_detection_keys *keys, const uint8_t *workspace); /* 0x0318ee54 */
void af_detection_refresh_saved_keys(struct af_detection_keys *keys, uint8_t *out_byte, const uint8_t *ws); /* 0x0318ef00 */
void af_detection_promote_by_key(const struct af_detection_slot_keys *slot, struct af_detection_candidate_list *cur); /* 0x0318ef98 */
int32_t af_detection_status_convert(int32_t status); /* 0x03190d60 */
int32_t af_detection_module_query(uint32_t id, const void *request, int32_t flag, uint8_t *reply); /* 0x03190d80 */
int32_t af_detection_records_read(uint16_t selector, uint32_t options, uint16_t capacity, uint32_t wait, uint8_t *records, uint16_t *count); /* 0x03191320 */
int32_t create_image_processor_task(void); /* 0x03191528 */
int32_t af_detection_module_call_flag1(uint64_t id, void *request, void *reply); /* 0x03191704 */
int32_t af_detection_module_call_flag0(uint64_t id, void *request, void *reply); /* 0x03191720 */
int32_t imgdc_service_request_stop(const void *descriptor); /* 0x0319173c */
int32_t af_detection_records_read_wait(uint16_t selector, uint32_t options, uint16_t capacity, uint8_t *records, uint16_t *count); /* 0x031917f0 */
int32_t af_detection_records_read_try(uint16_t selector, uint32_t options, uint16_t capacity, uint8_t *records, uint16_t *count); /* 0x03191810 */
int32_t imgdc_post_message(uint32_t id, uint32_t size, const void *payload); /* 0x03191ef0 */
int32_t af_detection_module_work(uint32_t id, const void *request, void *work); /* 0x03192284 */
extern volatile uint8_t movie_recording_state; /* 0x03a4211c */
extern volatile uint8_t af_movie_tracking_sensitivity; /* 0x0464d4b4 */
extern volatile uint32_t af_movie_lens_command_result; /* 0x049ad208 */
extern volatile uint32_t af_movie_measure_status; /* 0x049ad5b0 */
extern volatile uint16_t af_movie_state; /* 0x04ba0f28 */
void overlay_draw_normalize_colors(void); /* 0x0507d084 */
void overlay_draw_resource(int16_t x, int16_t y, uint64_t id, int16_t arg3, uint32_t mode, uint16_t x_scale_arg, uint16_t y_scale_arg); /* 0x0507d124 */
void overlay_draw_resource_aligned(int16_t x0, int16_t x1, int16_t y0, int16_t y1, uint32_t mode, uint32_t vertical_mode, uint64_t id, int16_t arg3, uint16_t x_scale, uint16_t y_scale); /* 0x0507d4a4 */
void overlay_draw_resource_span_ceil_cells(uint64_t id, uint8_t *out); /* 0x0507da90 */
void overlay_draw_resource_span_floor_cells(uint64_t id, uint8_t *columns, uint8_t *rows); /* 0x0507db98 */
int32_t ov48b_resource_arg3_default_cells(uint64_t id); /* 0x0507dc70 */
void overlay_draw_select_style(uint32_t style); /* 0x0507dd44 */
void overlay_draw_string(const void *text); /* 0x0507dd80 */
void overlay_draw_set_color_a_from_palette(uint32_t palette_index); /* 0x0507dfb4 */
void overlay_draw_set_color_b_from_palette(uint32_t palette_index); /* 0x0507e368 */
void overlay_draw_cell_fill(int8_t col0, int8_t row0, int8_t col1, int8_t row1, uint8_t p_value, uint32_t color_a, uint8_t color_b); /* 0x0507e464 */
void overlay_draw_pixel_fill(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t p_value, uint32_t color_a, uint8_t color_b); /* 0x0507e830 */
void overlay_draw_convert_rect_optional(int16_t *x, int16_t *y, uint16_t *w, uint16_t *h); /* 0x0507ef04 */
void overlay_draw_resource_at_cell(int8_t column, int8_t row, uint64_t id, uint32_t variant_flag); /* 0x0507efec */
void overlay_draw_cell_bitmap_fit(int8_t col, int8_t row, int8_t cols, int8_t rows, uint64_t id); /* 0x0507f330 */
void overlay_draw_resource_fit(int16_t x, int16_t y, int16_t width, int16_t height, uint64_t id, int16_t arg5, uint32_t mode, uint16_t x_scale_arg, uint16_t y_scale_arg); /* 0x0507f540 */
void overlay_draw_resource_in_cells(int8_t column, int8_t width_cells, int8_t row, int8_t height_cells, uint32_t align_x, uint32_t align_y, uint64_t id, int16_t arg3, uint16_t x_scale, uint16_t y_scale); /* 0x0507f948 */
void overlay_draw_item_draw(const struct ov48b_draw_item *item); /* 0x0507f9d8 */
void overlay_draw_item_reset(struct ov48b_draw_item *item); /* 0x0507fb54 */
void ui_rotation_angle_select(int16_t param_1); /* 0x05081c78 */
void overlay_set_aux_text(const char *text, uint8_t column, uint8_t row, uint8_t value_a, uint8_t value_b); /* 0x0508d8e8 */
void overlay_release_aux_text_busy(void); /* 0x0508da30 */
void uilib_debug_command(const char *sub, const char *argument); /* 0x0508ee2c */
void overlay_draw_menu_page(uint32_t menu_id, uint32_t page_mode); /* 0x0509d5d8 */
void overlay_draw_menu_popup(uint32_t menu_id, uint32_t page_mode, uint32_t flag); /* 0x0509e7f8 */
void ui_number_text_zero_fixup(char *buf, uint32_t value, uint32_t length, uint32_t mode); /* 0x050ab19c */
void overlay_draw_text_at_cell(int8_t column, int8_t row, const void *text); /* 0x050ac020 */
void overlay_draw_set_colors(uint32_t rgb_a, uint32_t alpha_a, uint32_t rgb_b, uint32_t alpha_b); /* 0x050acf7c */
void overlay_draw_set_color_entry(uint64_t arg0); /* 0x050acfc4 */
void overlay_draw_resource_row_span(uint64_t id, uint8_t *first, uint8_t *second); /* 0x050ad1f4 */
void overlay_draw_box_with_scheme(uint32_t column0, uint32_t row0, uint32_t column1, uint32_t row1, uint32_t style, uint32_t scheme); /* 0x050ad25c */
void overlay_draw_resource_in_box(uint64_t id); /* 0x050ad824 */
uint64_t ui_setting_get_value_with_overrides(uint32_t setting_id); /* 0x050b2e78 */
int64_t ui_draw_record_set_palette_colors(int64_t param_1, int32_t param_2, int32_t param_3, int32_t param_4, int32_t param_5, int32_t param_6, int32_t param_7); /* 0x050b8048 */
uint32_t overlay_scale_x(uint32_t arg0); /* 0x050c96b4 */
int32_t overlay_scale_y(uint16_t param_1); /* 0x050c9700 */
char *ui_status_text_format(uint32_t item_id); /* 0x050d5750 */
uint32_t ui_display_item_check(uint32_t index); /* 0x050d7cfc */
uint32_t ui_display_item_query(uint32_t index); /* 0x050d8304 */
uint64_t ui_menu_visible_row_field(uint32_t slot_index, uint32_t visible_pos, uint32_t field_1based); /* 0x050db5ec */
uint32_t ui_menu_page_first_row_index(void); /* 0x050e17d8 */
uint32_t ui_menu_visible_row_info_lookup(uint32_t menu_id, uint32_t target_visible_pos, struct ui_menu_row_info *row_info); /* 0x050e18f8 */
uint32_t ui_menu_visible_slot_is_selected(uint32_t visible_pos); /* 0x050e1ea8 */
char *ui_format_stored_value(void); /* 0x050ec834 */
uint32_t ui_setting_profile_value_get(uint32_t arg0); /* 0x050efbe8 */
uint32_t ui_menu_active_page_id(void); /* 0x050f0e40 */
void ui_menu_row_record_cached(uint32_t key_a, uint32_t key_b, uint32_t index, void *out); /* 0x050f188c */
void ui_menu_row_info_read_cached(uint32_t menu_id, uint32_t row_index, struct ui_menu_row_info *info); /* 0x050f18e4 */
uint32_t ui_menu_row_scan(void); /* 0x050f198c */
char *config_text_read_9(void); /* 0x050f249c */
char *config_text_read_10(void); /* 0x050f2568 */
char *config_text_read_26(void); /* 0x050f28f8 */
void overlay_draw_item_at_when_setting_a0b(int16_t first, int16_t second); /* 0x05310e10 */
void overlay_draw_setting_6b0_6a6_icon(int16_t x, int16_t y); /* 0x0532ae94 */
int32_t ov48b_draw_command(const char *format, uint32_t arg1, uint32_t arg2); /* 0x054878b4 */
uint32_t overlay_display_width(void); /* 0x054881e0 */
uint32_t overlay_display_height(void); /* 0x05488208 */
uint32_t overlay_display_size_class(void); /* 0x054885c0 */
float overlay_draw_half_04eae0f2_as_float(void); /* 0x054886d8 */
float overlay_draw_half_04eae0f6_as_float(void); /* 0x054886e8 */
uint32_t ov48b_text_to_glyph_codes(const uint8_t *text, uint16_t *glyphs); /* 0x05488a40 */
uint32_t overlay_draw_ascii_to_glyph_codes(const int16_t *src, int16_t *dst); /* 0x05488a78 */
uint32_t ov48b_lookup_resource_attributes(uint64_t id, uint8_t *count, uint16_t *cell); /* 0x05488ac0 */
uint32_t ov48b_text_metrics_offset(uint32_t a0, const void *entry, uint32_t p2, uint32_t p3, int32_t mode, int32_t position, uint32_t p6, const uint32_t *p7, const uint32_t *s0, const uint32_t *s1, uint16_t *alignment_out, uint16_t *width_out, uint16_t *second_out, uint32_t s5); /* 0x05488b48 */
uint32_t ov48b_resource_variant_extents(uint64_t id, uint32_t variant, uint32_t flag, uint16_t *out_a, uint16_t *out_b, uint16_t *out_c); /* 0x05488f7c */
uint32_t ov48b_text_run_matches_state(const struct ov48b_text_run *run, uint16_t first, uint16_t second); /* 0x05489124 */
int32_t ov48b_text_cache_find(uint32_t table, uint64_t id, int16_t width, int16_t height, const char *text); /* 0x0548929c */
void overlay_list_append_tail(uint16_t list, uint64_t *node); /* 0x05489530 */
uint8_t *overlay_pool_find_state_2_entry(uint32_t block); /* 0x05489580 */
uint8_t *overlay_pool_find_free_entry(uint16_t *index); /* 0x054895c0 */
uint32_t ov48b_text_run_scaled_size(const struct ov48b_text_run *run, uint16_t *width, uint16_t *height); /* 0x05489718 */
uint32_t ov48b_resource_class(uint64_t id); /* 0x054897f4 */
const uint16_t *ov48b_text_pointer(uint64_t id, uint32_t variant); /* 0x05489898 */
void overlay_draw_state_export_fields(uint8_t *out); /* 0x05489964 */
void overlay_draw_state_export_colors(uint8_t *out); /* 0x054899cc */
int32_t overlay_draw_queue_resource(int16_t x, int16_t y, uint16_t glyph_w, uint16_t glyph_h, uint16_t line_pitch, uint64_t id, const void *text, int16_t box_width, int16_t align, int16_t x_scale_arg, int16_t y_scale_arg); /* 0x05489c00 */
uint32_t ov48b_text_run_measure(const struct ov48b_text_run *run); /* 0x0548d524 */
void overlay_pool_release_entry(uint8_t *entry); /* 0x0548e0c8 */
int32_t ov48b_resource_width(uint64_t id); /* 0x0548e304 */
int32_t ov48b_resource_height(uint64_t id); /* 0x0548e380 */
void ov48b_resource_size(uint64_t id, uint16_t *width, uint16_t *height); /* 0x0548e400 */
uint32_t ov48b_resource_attribute_a(uint64_t id); /* 0x0548e460 */
uint32_t ov48b_resource_attribute_b(uint64_t id); /* 0x0548e4e0 */
uint32_t ov48b_resource_cell_value(uint64_t id); /* 0x0548e560 */
uint32_t ov48b_maximum_text_width(uint64_t id, const char *text, int32_t mode, uint16_t arg3, uint16_t arg4, uint16_t *max); /* 0x0548e620 */
uint32_t ov48b_resource_line_count(uint64_t id); /* 0x0548e7d8 */
int32_t ov48b_resource_arg3_default(uint64_t id); /* 0x0548e858 */
uint64_t ov48b_resource_record(uint64_t arg0); /* 0x0548e8b0 */
const uint16_t *ov48b_catalog_text(uint64_t id, uint32_t variant); /* 0x0548e8d4 */
int32_t ov48b_variant_mode(uint64_t id, uint32_t variant, uint32_t flag); /* 0x0548e954 */
void ov48b_resource_variant_scales(uint64_t id, uint32_t variant, int16_t *x_scale, int16_t *y_scale); /* 0x0548e9c0 */
uint32_t ov48b_special_metric_a(uint64_t id); /* 0x0548ea80 */
uint32_t ov48b_special_metric_b(uint64_t id); /* 0x0548ead0 */
uint32_t ov48b_special_resource_kind(uint64_t id); /* 0x0548eb20 */
void ov48b_resource_extents(uint64_t id, uint16_t *extents); /* 0x0548ebc0 */
void ov48b_resource_variant_widths(uint64_t id, uint16_t *widths); /* 0x0548ed10 */
uint64_t ov48b_set_language(uint32_t language); /* 0x0548ee00 */
uint32_t ov48b_text_size_query(const uint16_t *text, uint32_t out[3], uint32_t report); /* 0x0548f4c0 */
void ov48b_change_language(uint32_t language_type); /* 0x0548f9bc */
int32_t text_validate_mode(int32_t mode, int32_t length, const uint8_t *text); /* 0x054930c8 */
int32_t text_char_class_sjis(const uint8_t *text, int32_t mode); /* 0x05494bc4 */
uint32_t playcont_dispatch_sequence_handlers(uint32_t value); /* 0x059132c0 */
void playcont_task_entry(void); /* 0x05933258 */
int32_t queue_2b_message_send(uint32_t arg0, uint32_t arg1, uint32_t arg2, uint64_t arg3); /* 0x05933308 */
void playcont_report_sequence_trace(void); /* 0x05938650 */
void playcont_report_sequence_trace_text(uint64_t param_1); /* 0x059386ac */
int32_t reccf_usb_develop_read_step(void); /* 0x059681b0 */
uint32_t wlan_reserve_next_entry(void); /* 0x0596e044 */
uint32_t queue_2b_post_setting(uint32_t key, uint32_t value, uint32_t arg2); /* 0x0596e3d8 */
void pmdec_hw_stop(void); /* 0x0597c008 */
void pmdec_state_init(void); /* 0x0597c0e8 */
void pmdec_slots_reset(void); /* 0x0597c15c */
void pmdec_hw_limits_read(void); /* 0x0597c1e4 */
void prores_decode_init(void); /* 0x0597c2ec */
void pmdec_idle_slots_finish(void); /* 0x0597ca84 */
void pmdec_slot_report_decode_error(void); /* 0x0597cc5c */
uint32_t pmdec_frame_status(void); /* 0x0597cd28 */
void pmdec_stop_notify(void); /* 0x0597ce74 */
void pmdec_slot_report_display_error(void); /* 0x0597d004 */
void pmovtmcd_send_message(uint32_t id, uint32_t source, uint32_t payload_bytes, const void *payload); /* 0x0597d8cc */
void pmovtmcd_state_init(void); /* 0x0597da38 */
void pmovtmcd_notify_main(uint32_t value); /* 0x0597de10 */
void pmovtmcdout_send_message(uint32_t id, uint32_t source, uint32_t payload_bytes, const void *payload); /* 0x0597dfb4 */
void disp_error_send(uint32_t source, uint32_t value, uint64_t buffer); /* 0x0597e5c4 */
void disp_pending_callbacks_run(void); /* 0x0597eb28 */
void disp_callback_register(void); /* 0x0597eb98 */
uint32_t disp_mode_dispatch(void); /* 0x0597f8d8 */
void task74_state_init(void); /* 0x0597fca8 */
void task74_params_refresh(void); /* 0x0597fea0 */
void task74_callback_register(void); /* 0x0597fef4 */
void task74_state_reset(void); /* 0x05980248 */
void task74_event_post(uint32_t event, const void *callback, uint32_t secondary); /* 0x059802f4 */
void task74_event_post_default(void); /* 0x059803a0 */
void task74_pending_callbacks_run(void); /* 0x05980754 */
void task74_notify_main(void); /* 0x059808e0 */
void task74_device_settle(void); /* 0x059814b0 */
void task_queue_message_send(uint32_t queue, uint32_t id, uint32_t payload_bytes, const void *payload); /* 0x05981a60 */
int32_t task69_create(void); /* 0x05981ab0 */
uint32_t event_1804_1805_dispatch(void); /* 0x0598277c */
void cancel_timer_and_run_mode_stop(void); /* 0x05990850 */
void vmemo_submit_kind_request(int32_t kind); /* 0x05992504 */
void vmemo_send_flag_by_mode(uint32_t enable); /* 0x05993068 */
void vmemo_main_task(void); /* 0x05993b30 */
int32_t vmemo_post_command(uint16_t command, uint32_t size, const void *data); /* 0x05993e2c */
void vmemo_post_0x198c_for_code(uint32_t code); /* 0x05993f1c */
uint32_t vmemo_apply_status_command(void); /* 0x05994434 */
void dcf_db_update_info_slot_1(void); /* 0x05996070 */
void dcf_db_update_info_slot_2(void); /* 0x059960e4 */
void dcf_db_delete_slot_3_entry(void); /* 0x059961ec */
void dcf_folder_register_pending_name(void); /* 0x05996240 */
void dcf_db_update_folder_record(const char *name); /* 0x05996570 */
void dcf_info_record_capture(void); /* 0x05996f18 */
void *sqlite_mem3_malloc_unsafe(int32_t size); /* 0x0599ba80 */
int32_t sqlite_db_malloc_size(struct SqlDb *db, uint8_t *block); /* 0x0599bf40 */
void sqlite_dequote(uint8_t *text); /* 0x0599c0f0 */
int32_t sqlite_stricmp(const uint8_t *a, const uint8_t *b); /* 0x0599c160 */
int32_t sqlite_strnicmp(const uint8_t *a, const uint8_t *b, int32_t count); /* 0x0599c1d8 */
int32_t sqlite_atoi64(const uint8_t *text, int64_t *value, int32_t length, uint8_t encoding); /* 0x0599c2b0 */
struct HashElement *sqlite_hash_find_element(struct HashTable *table, const uint8_t *key, uint32_t *hash_out); /* 0x0599ca84 */
void sqlite_pcache_release(struct SqlPageHeader *page); /* 0x0599cdf0 */
void sqlite_btree_cell_adjust_size_for_overflow(struct SqlMemPage *page, const uint8_t *cell, struct SqlCellInfo *info); /* 0x0599d7c4 */
uint64_t sqlite_vdbe_int_value(struct SqlValue *value); /* 0x0599dde0 */
int32_t sqlite_walk_select(struct SqlWalker *walker, struct SqlSelect *select); /* 0x0599e214 */
int32_t sqlite_walk_expr(struct SqlWalker *walker, struct SqlExpr *expr); /* 0x0599e3cc */
uint8_t sqlite_expr_affinity(struct SqlExpr *expr); /* 0x0599e92c */
struct SqlExpr *sqlite_expr_skip_flagged_left(struct SqlExpr *expr); /* 0x0599ea10 */
int32_t sqlite_expr_vector_size(struct SqlExpr *expr); /* 0x0599eb2c */
int32_t sqlite_expr_node_is_constant(struct SqlWalker *walker, struct SqlExpr *expr); /* 0x0599efcc */
void sqlite_rename_token_remap(struct SqlRenameParse *parse, const void *to, const void *from); /* 0x0599f988 */
struct SqlRenameToken *sqlite_rename_token_find(struct SqlRenameParse *parse, struct SqlRenameContext *collect, const void *target); /* 0x0599f9d4 */
void sqlite_select_prep(struct SelectPrepParse *parse, uint8_t *select, uint8_t *outer_context); /* 0x059a0e48 */
uint64_t sqlite_where_expr_usage(struct WhereMaskSet *mask_set, struct SqlExpr *expr); /* 0x059a1514 */
void *sqlite_pager_lookup(struct Pager *pager, uint32_t page_number); /* 0x059a2cd4 */
void sqlite_rename_walk_with(struct SqlWalker *walker, struct SqlSelect *select); /* 0x059a3078 */
void sqlite_oom_fault(struct SqlDb *db); /* 0x059a4378 */
int16_t sqlite_log_est(uint64_t count); /* 0x059a4a74 */
int32_t sqlite_get_int32(const uint8_t *text, int32_t *value); /* 0x059a5600 */
void sqlite_free(void *block); /* 0x059a5d64 */
void sqlite_db_free(struct SqlDb *db, void **block); /* 0x059a5e08 */
void sqlite_db_free_checked(uint64_t arg0, uint64_t guard); /* 0x059a5e78 */
void sqlite_vdbe_mem_clear_extern_and_set_null(struct SqlMemValue *value); /* 0x059a6854 */
uint32_t sqlite_api_exit(struct SqliteConnection *db, uint32_t rc); /* 0x059a6b2c */
void sqlite_vdbe_mem_clear(struct SqliteMem *value); /* 0x059a6e78 */
void sqlite_vdbe_free_p4(struct SqlDb *db, int32_t type_code, uint64_t operand); /* 0x059a6f34 */
void sqlite_vdbe_append_p4(struct SqliteVdbe *vdbe, void *p4, int32_t p4_type); /* 0x059a6fec */
void sqlite_pcache_free(void **page); /* 0x059a739c */
void sqlite_free_list(void **head); /* 0x059a7860 */
void *sqlite_malloc(uint64_t size); /* 0x059a8154 */
void *sqlite_hash_insert(struct HashTable *table, const uint8_t *key, void *data); /* 0x059a9474 */
void sqlite_delete_table(struct SqliteConnection *db, struct SqliteTable *table); /* 0x059a967c */
void sqlite_select_clear(void *db, struct SqliteSelect *select, int32_t free_select); /* 0x059a9970 */
void sqlite_expr_delete_nn(void *db, struct SqliteExpr *expr); /* 0x059a9a90 */
void sqlite_where_info_free(struct SqlDb *db, struct SqlWhereInfo *info); /* 0x059a9c9c */
void sqlite_expr_list_delete_nn(void *db, struct SqliteExprList *list); /* 0x059a9d50 */
void sqlite_parse_object_reset(struct SqlParseObject *parse); /* 0x059a9dd0 */
void sqlite_vdbe_set_num_cols(void *vdbe, int32_t num_cols); /* 0x059aadd0 */
char *sqlite_db_str_n_dup(void *db, const char *text, uint64_t length); /* 0x059ab740 */
void sqlite_vdbe_resolve_label(void *vdbe, int32_t label); /* 0x059abbf8 */
void sqlite_str_accum_enlarge_and_append(struct SqliteStrAccum *accumulator, const char *source, int32_t count); /* 0x059abe08 */
void sqlite_str_accum_append(struct SqliteStrAccum *accumulator, const char *source, int32_t count); /* 0x059abe6c */
int32_t sqlite_vdbe_add_op3(struct SqliteVdbe *vdbe, int32_t opcode, int32_t p1, int32_t p2, int32_t p3); /* 0x059ac108 */
int32_t sqlite_vdbe_add_op4(void *vdbe, int32_t opcode, int32_t p1, int32_t p2, int32_t p3, void *p4, int32_t p4_type); /* 0x059ac230 */
uint32_t sqlite_vdbe_sorter_sort(struct SortTask *task, struct SortList *list); /* 0x059ae59c */
int32_t sqlite_pager_commit_phase_one(struct SqlitePager *pager, const char *super_journal, int32_t no_sync); /* 0x059af608 */
struct SqliteExpr *sqlite_expr_dup(void *db, const struct SqliteExpr *expr, int32_t dup_flags, uint8_t **buffer); /* 0x059b08bc */
int32_t sqlite_vdbe_mem_set_str(struct SqliteMem *cell, const uint8_t *text, int32_t length, uint8_t encoding, void (*destructor)(void *)); /* 0x059b1f94 */
void sqlite_vdbe_set_col_name(void *vdbe, int32_t col_index, int32_t name_type, const uint8_t *name, void (*destructor)(void *)); /* 0x059b2238 */
void *sqlite_create_agg_context(struct SqliteContext *context, int32_t size); /* 0x059b28f4 */
void *sqlite_value_to_text(struct SqliteMem *value, uint8_t encoding); /* 0x059b34d0 */
void *sqlite_value_text(struct SqliteMem *value, uint8_t encoding); /* 0x059b3574 */
void sqlite_vxprintf(struct SqliteStrAccum *accumulator, const char *format, struct Aapcs64VaList *ap); /* 0x059b3624 */
char *sqlite_vmprintf(void *db, const char *format, struct Aapcs64VaList *ap); /* 0x059b88b0 */
uint32_t sqlite_expr_check_columns(uint64_t param_1, struct SqlExpr *param_2); /* 0x059b8b98 */
int32_t sqlite_resolve_expr_names(uint8_t *name_ctx, uint8_t *expr); /* 0x059b8f40 */
int32_t sqlite_resolve_expr_list_names(uint8_t *name_ctx, uint8_t *expr_list); /* 0x059b9074 */
uint64_t sqlite_pexpr(uint64_t parse, uint32_t op, uint64_t left, uint64_t right); /* 0x059b9360 */
struct SrcList *sqlite_src_list_append_list(uint64_t *param_1, struct SrcList *param_2, struct SrcList *param_3); /* 0x059b9d18 */
struct SrcList *sqlite_src_list_append(uint64_t *param_1, struct SrcList *param_2, struct NameToken *param_3, struct NameToken *param_4); /* 0x059b9d9c */
uint64_t sqlite_binary_compare_coll_seq(int64_t *param_1, uint8_t *param_2, uint8_t *param_3); /* 0x059bb510 */
int32_t sqlite_vdbe_record_compare_with_skip(uint32_t key_size, const uint8_t *key, struct SqliteUnpackedRecord *unpacked, uint32_t skip); /* 0x059c0110 */
uint32_t sqlite_value_from_expr(void *db, struct SqliteValueExpr *expr, uint32_t encoding_arg, uint32_t affinity_arg, struct SqliteMem **value_out, void *context); /* 0x059c1594 */
void sqlite_window_link(struct SqliteSelect *select, struct SqliteWindow *window); /* 0x059c2118 */
struct SqliteWhereTerm *sqlite_where_scan_next(struct SqliteWhereScan *scan); /* 0x059c6188 */
void sqlite_pager_unlock_and_rollback(struct SqlitePager *pager); /* 0x059da060 */
uint32_t sqlite_btree_commit_phase_two(struct SqliteBtree *btree, uint32_t cleanup); /* 0x059dc774 */
uint32_t sqlite_close(struct SqliteDb *db, uint32_t force_zombie); /* 0x059dd810 */
uint32_t sqlite_finalize(void **statement); /* 0x059de494 */
void *sqlite_locate_table(uint8_t *param_1, uint32_t param_2, const uint8_t *param_3, const uint8_t *param_4); /* 0x059e7128 */
void wlan_peer_table_update(uint32_t op, const uint8_t *mac); /* 0x059fb7bc */
void wlan_socket_release(uint32_t index); /* 0x059fb9d0 */
void lan_deinit(uint32_t step); /* 0x059fc204 */
void lan_init(uint32_t step); /* 0x059fc45c */
void wlan_hw_reset_pulse(void); /* 0x059fcba4 */
void wlan_init_tcp(void); /* 0x059fccd0 */
void wlan_show_ip_address(void); /* 0x059fcd30 */
int32_t wlan_start(uint64_t config, uint32_t mode, uint32_t five_ghz); /* 0x059fce9c */
void wlan_task_words_set(uint32_t mode); /* 0x059fd354 */
int32_t queue_message_send_18ae(void *arg); /* 0x059fd5a0 */
void socket_remote_close_notify(uint32_t index); /* 0x059fdc78 */
void socket_receive_discard(uint32_t index); /* 0x059fe540 */
void socket_receive_notify(void); /* 0x059fe8a4 */
void socket_accept(uint32_t listener, uint32_t first); /* 0x059ff99c */
uint64_t registered_buffer_allocate(uint32_t length, uint32_t tag); /* 0x05a001bc */
void registered_buffer_release(uint8_t *buffer); /* 0x05a0102c */
void image_socket_accept(uint32_t listener); /* 0x05a0bc38 */
int32_t image_socket_slot_for_id(uint32_t kind, int32_t socket_id, uint32_t *slot_out); /* 0x05a0c0f8 */
void image_socket_send_data(uint32_t index); /* 0x05a0c1a4 */
void image_socket_send_stop(uint32_t index); /* 0x05a0c404 */
void event_socket_accept(uint32_t listener); /* 0x05a0da28 */
int32_t event_socket_slot_for_id(uint32_t kind, int32_t socket_id, uint32_t *slot_out); /* 0x05a0deec */
void event_socket_send_data(uint32_t index); /* 0x05a0df98 */
void event_socket_send_stop(uint32_t index); /* 0x05a0e204 */
uint8_t utf16le_prefixed_name_build(const uint8_t *name, uint8_t *out); /* 0x05a17e88 */
void sicd_set_error_status(uint32_t status); /* 0x05a1f2e0 */
void volume_init_once(void); /* 0x05a26a28 */
void pcautosave_parse_message(const char *text, uint32_t *out); /* 0x05a27cc0 */
uint32_t network_stack_configure(uint32_t arg, uint32_t mode); /* 0x05a295c0 */
void network_wps_request(const char *arg0, const char *identifier, const char *model0, const char *model1, const char *serial); /* 0x05a29824 */
int32_t network_select_channel(uint32_t mode, uint32_t five_ghz); /* 0x05a298e4 */
uint8_t *network_scan_result_get(void); /* 0x05a29b90 */
uint32_t ipv4_text_parse(const uint8_t *text); /* 0x05a2a924 */
uint32_t ipv4_prefix_text_netmask(const uint8_t *text); /* 0x05a2a9e4 */
int32_t aiproc_memory_release(void); /* 0x05a375c0 */
uint8_t *aiproc_pool1_alloc_or_fail(uint64_t size); /* 0x05a3a3b4 */
uint8_t *aiproc_pool2_alloc_or_fail(uint64_t size); /* 0x05a3a3fc */
struct AiprocBufferHandle *aiproc_buffer_handle_create_pool1(uint64_t size); /* 0x05a3a708 */
struct AiprocBufferHandle *aiproc_buffer_handle_create_pool2(uint64_t size); /* 0x05a3a7c0 */
uint64_t aiproc_hash_word(uint32_t key); /* 0x05a3ad44 */

#endif /* FM_AARCH64_API_GENERATED_H */
