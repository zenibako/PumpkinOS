void pumpkin_registry_create(UInt32 creator);
// What a deploy did, for the confirmation the Launcher shows
typedef struct {
  int installed, updated, failed;
  char names[160];      // installed or updated databases, comma separated
  char last[32];        // the last one, for a single file message
  char failFile[64];    // the first file that failed
  char failReason[48];  // and why
} deploy_report_t;

int pumpkin_deploy_files_session(vfs_session_t *session, char *path, void (*callback)(void *data, char *msg), void *data);
int pumpkin_deploy_files_report(vfs_session_t *session, char *path, void (*callback)(void *data, char *msg), void *data, deploy_report_t *report);
int pumpkin_deploy_from_image(vfs_session_t *session, uint8_t *p, uint32_t size);
void pumpkin_remove_locks(vfs_session_t *session, char *path);
