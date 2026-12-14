/* All calls share threads_mutex with SetThreadPriority and thread exit. */
static int priority_set_locked(thread_state *state, int value) {
    int result = setpriority(PRIO_PROCESS, (id_t)state->tid, value);
    if (!result) ++state->priority_changes;
    return result;
}
int win64_priority_temporary(int value, int *saved, uint64_t *version) {
    int changed = 0;
    pthread_mutex_lock(&threads_mutex);
    if (current && !current->finishing) {
        errno = 0;
        int old = getpriority(PRIO_PROCESS, (id_t)current->tid);
        if (!errno && old < value && !setpriority(PRIO_PROCESS, (id_t)current->tid, value)) {
            *saved = old;
            *version = current->priority_changes;
            changed = 1;
        }
    }
    pthread_mutex_unlock(&threads_mutex);
    return changed;
}
int win64_priority_restore(int saved, uint64_t version) {
    int retry = 0;
    pthread_mutex_lock(&threads_mutex);
    if (current && !current->finishing && current->priority_changes == version)
        retry = setpriority(PRIO_PROCESS, (id_t)current->tid, saved) != 0;
    pthread_mutex_unlock(&threads_mutex);
    return retry;
}
