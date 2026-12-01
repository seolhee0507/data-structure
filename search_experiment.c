/*
 * Interpolation Search, Binary Search, and Indexed Sequential Search
 * Input: CSV with columns ID,NAME,GENDER,KOREAN_GRADE,ENGLISH_GRADE,MATH_GRADE
 * Compile: gcc -O2 -std=c11 -Wall -Wextra -o search_experiment search_experiment.c
 * Run:     ./search_experiment students.csv
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <limits.h>

#define LINE_SIZE 1024
#define MAX_KEYS 32
#define REPEAT_COUNT 1000
#define BUILD_REPEAT 1000

typedef struct {
    int id;
    char name[128];
    char gender;
    int korean, english, math;
    int total;
} Student;

typedef struct {
    int max_total;
    size_t start;
    size_t end; /* exclusive */
} IndexEntry;

typedef struct {
    long long comparisons;
    size_t first;
    size_t last; /* exclusive */
    int found;
} SearchResult;

static int compare_ints(const void *a, const void *b) {
    const Student *x = (const Student *)a;
    const Student *y = (const Student *)b;
    if (x->total < y->total) return -1;
    if (x->total > y->total) return 1;
    if (x->id < y->id) return -1;
    if (x->id > y->id) return 1;
    return 0;
}

/* One numeric key-vs-record comparison is counted per call. */
static int cmp_total(const Student *s, int key, long long *count) {
    (*count)++;
    if (s->total < key) return -1;
    if (s->total > key) return 1;
    return 0;
}

static int load_csv(const char *path, Student **out, size_t *count) {
    FILE *fp = fopen(path, "r");
    if (!fp) {
        perror("CSV open failed");
        return 0;
    }
    char line[LINE_SIZE];
    size_t cap = 1024, n = 0;
    Student *arr = (Student *)malloc(cap * sizeof(Student));
    if (!arr) { fclose(fp); return 0; }

    if (!fgets(line, sizeof(line), fp)) {
        fprintf(stderr, "CSV file is empty.\n");
        free(arr); fclose(fp); return 0;
    }

    while (fgets(line, sizeof(line), fp)) {
        Student s;
        int fields = sscanf(line, " %d,%127[^,],%c,%d,%d,%d",
                            &s.id, s.name, &s.gender,
                            &s.korean, &s.english, &s.math);
        if (fields != 6) {
            /* Ignore blank or malformed rows rather than using partial data. */
            continue;
        }
        s.total = s.korean + s.english + s.math;
        if (n == cap) {
            cap *= 2;
            Student *tmp = (Student *)realloc(arr, cap * sizeof(Student));
            if (!tmp) { free(arr); fclose(fp); return 0; }
            arr = tmp;
        }
        arr[n++] = s;
    }
    fclose(fp);
    if (n == 0) { free(arr); return 0; }
    *out = arr;
    *count = n;
    return 1;
}

static SearchResult finish_range(const Student *a, size_t n, size_t pos,
                                 int key, long long *comparisons) {
    SearchResult r = {0, 0, 0, 0};
    if (pos >= n) return r;
    if (cmp_total(&a[pos], key, comparisons) != 0) return r;
    r.found = 1;
    r.first = pos;
    r.last = pos + 1;
    while (r.last < n && cmp_total(&a[r.last], key, comparisons) == 0)
        r.last++;
    return r;
}

/* Lower-bound binary search, followed by a common duplicate-range scan. */
static SearchResult binary_search_all(const Student *a, size_t n, int key,
                                      long long *comparisons) {
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = cmp_total(&a[mid], key, comparisons);
        if (c < 0) lo = mid + 1;
        else hi = mid;
    }
    return finish_range(a, n, lo, key, comparisons);
}

/* Interpolation-based lower bound. It is guarded for equal endpoints and
   always reduces the [lo, hi) interval, including duplicate-heavy data. */
static SearchResult interpolation_search_all(const Student *a, size_t n,
                                              int key, long long *comparisons) {
    size_t lo = 0, hi = n;
    while (lo < hi) {
        int c_lo = cmp_total(&a[lo], key, comparisons);
        if (c_lo >= 0) { hi = lo; break; }

        int c_hi = cmp_total(&a[hi - 1], key, comparisons);
        if (c_hi < 0) { lo = hi; break; }

        if (hi - lo == 1) { lo = hi; break; }

        long long low_value = a[lo].total;
        long long high_value = a[hi - 1].total;
        if (high_value == low_value) {
            /* All remaining values are equal; c_lo already proved key > them. */
            lo = hi;
            break;
        }

        long double fraction = ((long double)key - low_value) /
                               ((long double)high_value - low_value);
        size_t span = hi - lo - 1;
        size_t pos = lo + (size_t)(fraction * (long double)span);
        if (pos < lo) pos = lo;
        if (pos >= hi) pos = hi - 1;

        int c = cmp_total(&a[pos], key, comparisons);
        if (c < 0) lo = pos + 1;
        else hi = pos;
    }
    return finish_range(a, n, lo, key, comparisons);
}

static IndexEntry *build_index(const Student *a, size_t n, size_t m) {
    if (m == 0 || m > n) return NULL;
    IndexEntry *idx = (IndexEntry *)malloc(m * sizeof(IndexEntry));
    if (!idx) return NULL;
    for (size_t i = 0; i < m; i++) {
        size_t start = (i * n) / m;
        size_t end = ((i + 1) * n) / m;
        idx[i].start = start;
        idx[i].end = end;
        idx[i].max_total = a[end - 1].total;
    }
    return idx;
}

/* Sequentially inspect index maxima, then the selected block. If a total
   equals a block maximum, continue into following blocks with the same max
   so duplicates split across block boundaries are all included. */
static SearchResult indexed_search_all(const Student *a, size_t n,
                                       const IndexEntry *idx, size_t m,
                                       int key, long long *comparisons) {
    SearchResult r = {0, 0, 0, 0};
    size_t block = 0;
    for (; block < m; block++) {
        (*comparisons)++;
        if (idx[block].max_total >= key) break;
    }
    if (block == m) return r;

    for (size_t b = block; b < m; b++) {
        for (size_t j = idx[b].start; j < idx[b].end; j++) {
            int c = cmp_total(&a[j], key, comparisons);
            if (c < 0) continue;
            if (c == 0) {
                if (!r.found) { r.found = 1; r.first = j; }
                r.last = j + 1;
                continue;
            }
            break;
        }
        if (idx[b].max_total > key) break;
    }
    (void)n;
    return r;
}

static int contains_key(const int *a, size_t n, int key) {
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (a[mid] < key) lo = mid + 1;
        else hi = mid;
    }
    return lo < n && a[lo] == key;
}

static size_t make_keys(const Student *a, size_t n, int *keys, int *is_success) {
    int *unique = (int *)malloc(n * sizeof(int));
    if (!unique) return 0;
    size_t u = 0;
    for (size_t i = 0; i < n; i++)
        if (i == 0 || a[i].total != a[i - 1].total) unique[u++] = a[i].total;

    size_t k = 0;
    const size_t success_count = u < 10 ? u : 10;
    for (size_t i = 0; i < success_count; i++) {
        size_t p = success_count == 1 ? 0 : i * (u - 1) / (success_count - 1);
        keys[k] = unique[p]; is_success[k++] = 1;
    }

    /* Include every missing integer score in the observed range, then one
       value just outside each end. This dataset has a small number of gaps. */
    int minv = unique[0], maxv = unique[u - 1];
    for (int v = minv; v <= maxv && k < MAX_KEYS - 2; v++) {
        if (!contains_key(unique, u, v)) {
            keys[k] = v; is_success[k++] = 0;
        }
    }
    if (k < MAX_KEYS) { keys[k] = minv - 1; is_success[k++] = 0; }
    if (k < MAX_KEYS) { keys[k] = maxv + 1; is_success[k++] = 0; }
    free(unique);
    return k;
}

static double elapsed_seconds(clock_t start, clock_t end) {
    return (double)(end - start) / (double)CLOCKS_PER_SEC;
}

int main(int argc, char **argv) {
    const char *csv_path = argc >= 2 ? argv[1] : "students.csv";
    Student *students = NULL;
    size_t n = 0;
    if (!load_csv(csv_path, &students, &n)) {
        fprintf(stderr, "Failed to load student data: %s\n", csv_path);
        return 1;
    }
    qsort(students, n, sizeof(Student), compare_ints);

    int keys[MAX_KEYS], success[MAX_KEYS];
    size_t key_count = make_keys(students, n, keys, success);
    if (key_count == 0) { fprintf(stderr, "No search keys generated.\n"); free(students); return 1; }

    printf("Loaded students: %zu\n", n);
    printf("Total score range: %d ~ %d\n", students[0].total, students[n - 1].total);
    printf("Search keys: %zu (successful: ", key_count);
    size_t succ_count = 0;
    for (size_t i = 0; i < key_count; i++) succ_count += (size_t)success[i];
    printf("%zu, unsuccessful: %zu)\n\n", succ_count, key_count - succ_count);

    long long total_comp[2] = {0, 0};
    clock_t start, end;
    start = clock();
    for (int rep = 0; rep < REPEAT_COUNT; rep++)
        for (size_t q = 0; q < key_count; q++)
            (void)binary_search_all(students, n, keys[q], &total_comp[0]);
    end = clock();
    double binary_time = elapsed_seconds(start, end) /
                         ((double)REPEAT_COUNT * (double)key_count);

    start = clock();
    for (int rep = 0; rep < REPEAT_COUNT; rep++)
        for (size_t q = 0; q < key_count; q++)
            (void)interpolation_search_all(students, n, keys[q], &total_comp[1]);
    end = clock();
    double interpolation_time = elapsed_seconds(start, end) /
                                ((double)REPEAT_COUNT * (double)key_count);

    double denominator = (double)REPEAT_COUNT * (double)key_count;
    printf("[Experiment 1] Method                 Avg.Comparisons    Avg.Time (us)\n");
    printf("---------------------------------------------------------------------\n");
    printf("Binary Search          %14.3f    %12.4f\n", total_comp[0] / denominator, binary_time * 1e6);
    printf("Interpolation Search   %14.3f    %12.4f\n\n", total_comp[1] / denominator, interpolation_time * 1e6);

    const size_t m_values[] = {5, 10, 20, 50, 100, 200, 300};
    const size_t m_count = sizeof(m_values) / sizeof(m_values[0]);
    double best_time = 1e100;
    double best_comp = 1e100;
    size_t best_m = 0;

    printf("[Experiment 2] Index Size (m)    Avg.Comparisons    Avg.Time (us)    Build.Time (us)\n");
    printf("------------------------------------------------------------------------------------\n");
    for (size_t mi = 0; mi < m_count; mi++) {
        size_t m = m_values[mi];
        if (m > n) continue;
        IndexEntry *idx = NULL;
        start = clock();
        for (int b = 0; b < BUILD_REPEAT; b++) {
            IndexEntry *tmp = build_index(students, n, m);
            if (!tmp) { fprintf(stderr, "Index allocation failed.\n"); free(students); return 1; }
            free(idx);
            idx = tmp;
        }
        end = clock();
        double build_time = elapsed_seconds(start, end) / BUILD_REPEAT;

        long long comparisons = 0;
        start = clock();
        for (int rep = 0; rep < REPEAT_COUNT; rep++)
            for (size_t q = 0; q < key_count; q++)
                (void)indexed_search_all(students, n, idx, m, keys[q], &comparisons);
        end = clock();
        double avg_time = elapsed_seconds(start, end) / denominator;
        double avg_comp = comparisons / denominator;
        printf("%-17zu %16.3f    %12.4f    %14.4f\n", m, avg_comp, avg_time * 1e6, build_time * 1e6);

        if (avg_comp < best_comp || (avg_comp == best_comp && avg_time < best_time)) {
            best_time = avg_time;
            best_comp = avg_comp;
            best_m = m;
        }
        free(idx);
    }
    printf("\nBest Index Size (by avg. comparisons; time as tie-break): %zu\n", best_m);

    /* Explicitly verify that each algorithm returns the same matching range. */
    for (size_t q = 0; q < key_count; q++) {
        long long c1 = 0, c2 = 0, c3 = 0;
        SearchResult b = binary_search_all(students, n, keys[q], &c1);
        SearchResult p = interpolation_search_all(students, n, keys[q], &c2);
        IndexEntry *idx = build_index(students, n, 50);
        SearchResult x = indexed_search_all(students, n, idx, 50, keys[q], &c3);
        free(idx);
        if (b.found != p.found || b.found != x.found ||
            (b.found && (b.first != p.first || b.last != p.last ||
                         b.first != x.first || b.last != x.last))) {
            fprintf(stderr, "Search verification failed for key %d: B=%d[%zu,%zu) I=%d[%zu,%zu) X=%d[%zu,%zu)\n", keys[q], b.found,b.first,b.last,p.found,p.first,p.last,x.found,x.first,x.last);
            free(students); return 2;
        }
    }
    printf("Verification: all methods returned identical matching ranges for all test keys.\n");
    free(students);
    return 0;
}
