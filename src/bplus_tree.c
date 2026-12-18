// Compile with: gcc -std=c99 -Wall -Wextra src/bplus_tree.c -o bplus_tree
// Run with: ./bplus_tree data/sample.csv 

#include <stdio.h>//I/O operations
#include <stdlib.h>//Memory control
#include <string.h>//String operations
#include <ctype.h>//Char operations
#include <stdbool.h>//Boolean operations
#include <time.h>
#include <math.h>//For time calculations

int MAX_ORDER;//Maximum keys per node (up to MAX_ORDER+1 children)
#define LINE_LEN 256//Max line character
#define RUN_BUFFER_SIZE 512//The capacity of the min-heap created for replacement selection

//To permanently copy temporary data from a file into memory and store it safely in a struct.(to keep original value)
char *copy_string(const char *s) {
    char *d = malloc(strlen(s) + 1);
    if (d) strcpy(d, s);
    return d;
}

//Removes leading and trailing spaces from a line in a csv file and converts it to lowercase.
char *trim_and_lower(const char *s) {
    while (isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len && isspace((unsigned char)s[len-1])) len--;
    char *res = malloc(len + 1);
    for (size_t i=0; i<len; i++) res[i] = (char)tolower((unsigned char)s[i]);
    res[len] = '\0';
    return res;
}

// ==================== STRUCTS ====================
//Records for csv file
typedef struct Record {
    char *uuid;
    char *university;
    char *department;
    float score;
} Record;


typedef struct LLNode {
    Record *record;
    struct LLNode *next;
} LLNode;

//Btree node
typedef struct BPTreeNode {
    bool is_leaf;
    int num_keys;
    char **keys;
    struct BPTreeNode **children;
    LLNode **values;
    struct BPTreeNode *next;
    struct BPTreeNode *prev;
} BPTreeNode;

//For merge functions
typedef struct {
    FILE *fp;
    Record *current;
    int run_id;
} RunSource;

//Max heap for score-ordered linked lists
typedef struct {
    Record **data;
    int size;
} MinHeap;

//To protect heap feature
void heapify_down(MinHeap *heap, int index) {
    int smallest = index;
    int left = 2 * index + 1;
    int right = 2 * index + 2;

    if (left < heap->size && heap->data[left]->score > heap->data[smallest]->score)
        smallest = left;
    if (right < heap->size && heap->data[right]->score > heap->data[smallest]->score)
        smallest = right;

    if (smallest != index) {
        Record *tmp = heap->data[index];
        heap->data[index] = heap->data[smallest];
        heap->data[smallest] = tmp;
        heapify_down(heap, smallest);
    }
}

//To protect heap feature
void heapify_up(MinHeap *heap, int index) {
    if (index == 0) return;
    int parent = (index - 1) / 2;
    if (heap->data[index]->score > heap->data[parent]->score) {
        Record *tmp = heap->data[index];
        heap->data[index] = heap->data[parent];
        heap->data[parent] = tmp;
        heapify_up(heap, parent);
    }
}

//Adds a new record to heap
void insert_heap(MinHeap *heap, Record *rec) {
    heap->data[heap->size++] = rec;
    heapify_up(heap, heap->size - 1);
}

//Returns the highest-scoring element in the heap (root)
Record *extract_min(MinHeap *heap) {
    if (heap->size == 0) return NULL;
    Record *min = heap->data[0];
    heap->data[0] = heap->data[--heap->size];
    heapify_down(heap, 0);
    return min;
}

//Metrics variables
int split_count = 0;
int tree_height = 0;
size_t memory_usage = 0;

//==================== FUNCTIONS PROTOTYPES ====================
Record *parse_line(char *line);
int split_internal(BPTreeNode *node, char *new_key, BPTreeNode *new_child_node,char **promoted_key, BPTreeNode **new_internal_out);
int split_leaf(BPTreeNode *leaf, Record *rec, char *normalized_key,char **promoted_key, BPTreeNode **new_leaf_out);
void insert_sequential(BPTreeNode **root, Record *rec);
int insert_recursive(BPTreeNode *node, Record *rec, char *normalized_key,char **promoted_key, BPTreeNode **new_child) ;
void print_metrics(int mode, double seq_avg_seek);
static size_t tree_bytes(BPTreeNode *node);
LLNode *replacement_selection_sort(Record **arr, int n); 
LLNode *gather_all_values_with_key(BPTreeNode *root, const char *key);
void search(BPTreeNode *root);
int compare_records(Record *a, Record *b);
void heapify(Record **heap, int size, int idx);
void build_heap(Record **heap, int size); 
int generate_runs_with_replacement_selection(FILE *input);
Record *read_record(FILE *fp);
int compare_run_records(RunSource *a, RunSource *b);
BPTreeNode* bulk_load_from_sorted_file(const char *filename);
void merge_runs_batch(char **run_files, int count, const char *output_file);
void merge_all_batches_then_final(int total_runs, int batch_size, const char *final_output);
void cleanup_record(Record *r);
BPTreeNode* build_internal_nodes(BPTreeNode **children, int child_count);
void free_bptree(BPTreeNode *node);
void free_ll_list(LLNode *head);
double count_nodes(BPTreeNode *node);

//Creates a Record object from the CSV line[strtok->String fragmentation | strdup->String copy]
Record *parse_line(char *line) {
    char *fields[4];
    fields[0] = line;
    for (int i=1; i<4; i++) {
        char *comma = strchr(fields[i-1], ',');
        if (!comma) return NULL;
        *comma = 0;
        fields[i] = comma+1;
    }
    if (strchr(fields[3], ',') || !*fields[0] || !*fields[1]) return NULL;
    char *end;
    float score = strtof(fields[3], &end);
    if (end == fields[3] || !isfinite(score)) return NULL;
    while (isspace((unsigned char)*end)) end++;
    if (*end) return NULL;
    char *department = trim_and_lower(fields[2]);
    if (!*department) { free(department); return NULL; }
    Record *r = malloc(sizeof(Record));
    r->uuid = copy_string(fields[0]);
    r->university = copy_string(fields[1]);
    r->department = department;
    r->score = score;
    return r;
}

double count_nodes(BPTreeNode *node) {
    if (!node) return 0;

    double count = 1; // Kendisi

    if (!node->is_leaf) {
        for (int i = 0; i <= node->num_keys; i++) {
            count += count_nodes(node->children[i]);
        }
    }

    return count;
}


//Build a score-ordered linked list using a max heap
LLNode *replacement_selection_sort(Record **arr, int n) {
    MinHeap heap = {.data = malloc(sizeof(Record*) * n), .size = 0};

    //Add all records into heap
    for (int i = 0; i < n; ++i)
        insert_heap(&heap, arr[i]);

    LLNode *head = NULL, *tail = NULL;

    while (heap.size > 0) {
        Record *min = extract_min(&heap);
        LLNode *node = malloc(sizeof(LLNode));
        node->record = min;
        node->next = NULL;

        if (!head)
            head = tail = node;
        else {
            tail->next = node;
            tail = node;
        }
    }
    free(heap.data);
    return head;
}



    

//Returns all university records for the given key (key = department name) in Btree(for search function)
LLNode *gather_all_values_with_key(BPTreeNode *root, const char *key) {
    BPTreeNode *node=root;
    while (node && !node->is_leaf) {
        int i=0;
        while (i<node->num_keys && strcmp(key,node->keys[i])>=0) i++;
        node=node->children[i];
    }
    if (node) for (int i=0;i<node->num_keys;i++)
        if (!strcmp(node->keys[i],key)) return node->values[i];
    return NULL;
}

//Gets department and rank from user and brings the requested record[stdin->data entered from the keyboard]
void search(BPTreeNode *root) {
    char dep[100];
    int rank;

    printf("Please enter the department name to search:\n>> ");
    if (!fgets(dep, sizeof(dep), stdin)) return;
    dep[strcspn(dep, "\n")] = 0; // Remove newline
    char *clean_dep = trim_and_lower(dep);

    printf("Please enter the university rank in that department:\n>> ");
    if (scanf("%d", &rank) != 1 || rank <= 0) {
        printf("Invalid rank input.\n");
        free(clean_dep);
        getchar(); // Clean stdin
        return;
    }
    getchar(); // Remove leftover newline
    printf("\n");

    clock_t query_start = clock();
    LLNode *full_list = gather_all_values_with_key(root, clean_dep);

    if (!full_list) {
        printf("Department not found in the B+ Tree.\n");
        free(clean_dep);
        return;
    }

    printf("Found department: %s\n", clean_dep);

    LLNode *curr = full_list;
    int idx = 1;
    bool found = false;

    while (curr) {
        if (curr->record != NULL) {
            if (idx == rank) {
                printf("Query search time: %.9f sec\n", (double)(clock()-query_start)/CLOCKS_PER_SEC);
                printf("\n %s is the university at rank %d with score %.2f\n",
                       curr->record->university, idx, curr->record->score);
                found = true;
                break;
            }
            idx++;
        }
        curr = curr->next;
    }

    if (!found) {
        printf("No university found at that rank.\n");
    }
    
    
    // The list belongs to the tree; do not free it here.
    free(clean_dep);
}



//======================SEQUENTIAL INSERT=========================
//Adds to the B+ tree one by one and in order.
void insert_sequential(BPTreeNode **root, Record *rec) {
    char *normalized = trim_and_lower(rec->department);
    Record *arr[1] = { rec };

    if (*root == NULL) {
        BPTreeNode *new_leaf = malloc(sizeof(BPTreeNode));
        new_leaf->is_leaf = true;
        new_leaf->num_keys = 1;
        new_leaf->keys = malloc(sizeof(char*));
        new_leaf->keys[0] = normalized;
        new_leaf->values = malloc(sizeof(LLNode*));
        new_leaf->values[0] = replacement_selection_sort(arr, 1);
        new_leaf->children = NULL;
        new_leaf->next = NULL;
        new_leaf->prev = NULL;
        *root = new_leaf;
        tree_height = 1;
        memory_usage += sizeof(BPTreeNode) + sizeof(char*) + sizeof(LLNode);
        return;
    }

    char *promoted_key = NULL;
    BPTreeNode *new_child = NULL;

    int root_split = insert_recursive(*root, rec, normalized, &promoted_key, &new_child);
    free(normalized);

    if (root_split) {
        // Special case: root is a leaf, create a new root
        if ((*root)->is_leaf) {
            (*root)->is_leaf = true; // Ensure old root still marked as leaf
            BPTreeNode *new_root = malloc(sizeof(BPTreeNode));
            new_root->is_leaf = false;
            new_root->num_keys = 1;
            new_root->keys = malloc(sizeof(char*));
            new_root->keys[0] = promoted_key;
            new_root->children = malloc(sizeof(BPTreeNode*) * 2);
            new_root->children[0] = *root;
            new_root->children[1] = new_child;
            new_root->values = NULL;
            new_root->next = NULL;
            *root = new_root;
            tree_height = 2;
            memory_usage += sizeof(BPTreeNode) + sizeof(char*) + 2 * sizeof(BPTreeNode*);
            return;
        }

        // General case: root is already internal
        BPTreeNode *old_root = *root;
        BPTreeNode *new_root = malloc(sizeof(BPTreeNode));
        if (!new_root) { perror("malloc failed for new_root"); exit(1); }

        new_root->is_leaf = false;
        new_root->num_keys = 1;
        new_root->keys = malloc(sizeof(char*));
        new_root->children = malloc(sizeof(BPTreeNode*) * 2);
        if (!new_root->keys || !new_root->children) {
            perror("malloc failed for new_root arrays"); exit(1);
        }

        new_root->keys[0] = promoted_key;
        new_root->children[0] = old_root;
        new_root->children[1] = new_child;
        new_root->values = NULL;
        new_root->next = NULL;

        *root = new_root;
        tree_height++;
        memory_usage += sizeof(BPTreeNode) + sizeof(char*) + 2 * sizeof(BPTreeNode*);
    }
}

int insert_recursive(BPTreeNode *node, Record *rec, char *normalized_key,
    char **promoted_key, BPTreeNode **new_child) {

    if (node->is_leaf) {
        for (int i = 0; i < node->num_keys; ++i) {
            if (strcmp(node->keys[i], normalized_key) == 0) {
                LLNode *existing = node->values[i];
                Record *temp_arr[1] = { rec };
                LLNode *new_node = replacement_selection_sort(temp_arr, 1);
                LLNode **position = &existing;
                while (*position && (*position)->record->score >= rec->score)
                    position = &(*position)->next;
                new_node->next = *position;
                *position = new_node;
                node->values[i] = existing;
                return 0;
            }
        }

        if (node->num_keys < MAX_ORDER) {
            char **temp_keys = realloc(node->keys, sizeof(char*) * (node->num_keys + 1));
            LLNode **temp_values = realloc(node->values, sizeof(LLNode*) * (node->num_keys + 1));
            if (!temp_keys || !temp_values) {
                perror("Realloc failed");
                exit(1);
            }
            node->keys = temp_keys;
            node->values = temp_values;

            int pos=node->num_keys;
            while(pos>0 && strcmp(normalized_key,node->keys[pos-1])<0) {
                node->keys[pos]=node->keys[pos-1];
                node->values[pos]=node->values[pos-1];
                pos--;
            }
            node->keys[pos] = copy_string(normalized_key);
            Record *temp_arr[1] = { rec };
            node->values[pos] = replacement_selection_sort(temp_arr, 1);

            node->num_keys++;
            memory_usage += sizeof(char*) + sizeof(LLNode);
            return 0;
        }

        split_count++;
        return split_leaf(node, rec, normalized_key, promoted_key, new_child);
    }

    // Defensive check
    if (node->is_leaf) {
        fprintf(stderr, "FATAL: Leaf node passed to insert_recursive as internal.\n");
        exit(1);
    }

    // Ensure children is allocated
    if (node->children == NULL) {
        node->children = malloc(sizeof(BPTreeNode*) * (MAX_ORDER + 1));
        for (int i = 0; i <= MAX_ORDER; ++i)
            node->children[i] = NULL;
    }

    int idx = 0;
    while (idx < node->num_keys && strcmp(normalized_key, node->keys[idx]) >= 0)
        idx++;

    if (node->children[idx] == NULL) {
        fprintf(stderr, "Invalid child access at idx = %d (num_keys = %d)\n", idx, node->num_keys);
        exit(1);
    }

    char *child_promoted = NULL;
    BPTreeNode *child_new = NULL;
    int child_split = insert_recursive(node->children[idx], rec, normalized_key, &child_promoted, &child_new);

    if (!child_split) return 0;

    if (node->num_keys < MAX_ORDER) {
        char **new_keys = realloc(node->keys, sizeof(char*) * (node->num_keys + 1));
        BPTreeNode **new_children = realloc(node->children, sizeof(BPTreeNode*) * (node->num_keys + 2));
        if (!new_keys || !new_children) {
            perror("Realloc failed");
            exit(1);
        }
        node->keys = new_keys;
        node->children = new_children;

        for (int i = node->num_keys; i > idx; --i) {
            node->keys[i] = node->keys[i - 1];
            node->children[i + 1] = node->children[i];
        }

        node->keys[idx] = child_promoted;
        node->children[idx + 1] = child_new;
        node->num_keys++;

        memory_usage += sizeof(char*) + sizeof(BPTreeNode*);
        return 0;
    }

    split_count++;
    return split_internal(node, child_promoted, child_new, promoted_key, new_child);
}


int split_leaf(BPTreeNode *leaf, Record *rec, char *normalized_key,
    char **promoted_key, BPTreeNode **new_leaf_out) {
    Record *temp_arr[1] = { rec };

    int total = leaf->num_keys + 1;
    char **all_keys = malloc(sizeof(char*) * total);
    LLNode **all_values = malloc(sizeof(LLNode*) * total);

    int inserted = 0;
    int placed = 0;
    for (int i = 0; i < leaf->num_keys; ++i) {
    if (!placed && strcmp(normalized_key, leaf->keys[i]) < 0) {
    all_keys[inserted] = copy_string(normalized_key);
    all_values[inserted++] = replacement_selection_sort(temp_arr, 1);
    placed = 1;
    }
    all_keys[inserted] = leaf->keys[i];
    all_values[inserted++] = leaf->values[i];
    }
    if (!placed) {
    all_keys[inserted] = copy_string(normalized_key);
    all_values[inserted] = replacement_selection_sort(temp_arr, 1);
    }

    // Yeni leaf oluştur
    BPTreeNode *new_leaf = malloc(sizeof(BPTreeNode));
    new_leaf->is_leaf = true;
    new_leaf->num_keys = 0;
    new_leaf->keys = malloc(sizeof(char*) * MAX_ORDER);
    new_leaf->values = malloc(sizeof(LLNode*) * MAX_ORDER);
    new_leaf->children = NULL;
    new_leaf->next = leaf->next;
    new_leaf->prev = leaf;
    if (leaf->next) leaf->next->prev = new_leaf;
    leaf->next = new_leaf;

    // Eski ve yeni leaf'lere keyleri dağıt
    int mid = total / 2;
    leaf->num_keys = 0;
    for (int i = 0; i < mid; ++i) {
    leaf->keys[i] = all_keys[i];
    leaf->values[i] = all_values[i];
    leaf->num_keys++;
    }

    for (int i = mid; i < total; ++i) {
    new_leaf->keys[new_leaf->num_keys] = all_keys[i];
    new_leaf->values[new_leaf->num_keys] = all_values[i];
    new_leaf->num_keys++;
    }

    // Promote key ve yeni leaf çıktılar olarak ayarla
    *promoted_key = copy_string(new_leaf->keys[0]);
    *new_leaf_out = new_leaf;

    memory_usage += sizeof(BPTreeNode) + MAX_ORDER * (sizeof(char*) + sizeof(LLNode));
    free(all_keys);
    free(all_values);
    return 1;
}


int split_internal(BPTreeNode *node, char *new_key, BPTreeNode *new_child_node,
    char **promoted_key, BPTreeNode **new_internal_out) {
    
    int total = node->num_keys + 1;
    char **all_keys = malloc(sizeof(char*) * total);
    BPTreeNode **all_children = malloc(sizeof(BPTreeNode*) * (total + 1));

    int pos=0;
    while (pos<node->num_keys && strcmp(new_key,node->keys[pos])>0) pos++;
    for (int i=0;i<pos;i++) all_keys[i]=node->keys[i];
    all_keys[pos]=new_key;
    for (int i=pos;i<node->num_keys;i++) all_keys[i+1]=node->keys[i];
    for (int i=0;i<=pos;i++) all_children[i]=node->children[i];
    all_children[pos+1]=new_child_node;
    for (int i=pos+1;i<=node->num_keys;i++) all_children[i+1]=node->children[i];
    int mid=total/2;
    *promoted_key=all_keys[mid];

    // --- Left Node (original) ---

    // Reallocate clean node arrays
    free(node->keys);
    free(node->children);
    node->keys = malloc(sizeof(char*) * MAX_ORDER);
    node->children = malloc(sizeof(BPTreeNode*) * (MAX_ORDER + 1));

    node->num_keys = 0;
    for (int i = 0; i < mid; ++i) {
        node->keys[i] = all_keys[i];
        node->children[i] = all_children[i];
        node->num_keys++;
    }
    node->children[mid] = all_children[mid];

    // --- Right Node (new) ---
    BPTreeNode *new_node = malloc(sizeof(BPTreeNode));
    new_node->is_leaf = false;
    new_node->num_keys = 0;
    new_node->keys = malloc(sizeof(char*) * MAX_ORDER);
    new_node->children = malloc(sizeof(BPTreeNode*) * (MAX_ORDER + 1));
    new_node->values = NULL;
    new_node->next = NULL;

    for (int i = mid + 1, j = 0; i < total; ++i, ++j) {
        new_node->keys[j] = all_keys[i];
        new_node->children[j] = all_children[i];
        new_node->num_keys++;
    }
    new_node->children[new_node->num_keys] = all_children[total];

    *new_internal_out = new_node;

    // Temizlik
    free(all_keys);
    free(all_children);

    return 1;
}






//===============AFTER THAT IT'S FOR BULK LOADING UNTIL MAIN======================
//Ranks multiple universities from the same department from highest to lowest
int compare_records(Record *a, Record *b) {
    int cmp = strcmp(a->department, b->department);
    if (cmp != 0) return cmp;
    // Aynı departmansa, büyük skor önce gelmeli (azalan skor)
    if (a->score > b->score) return -1;
    if (a->score < b->score) return 1;
    return 0;
}


//To protect heap feature(for replacement selection sort)
void heapify(Record **heap, int size, int idx) {
    int smallest = idx;
    int left = 2 * idx + 1;
    int right = 2 * idx + 2;

    if (left < size && compare_records(heap[left], heap[smallest]) < 0)
        smallest = left;
    if (right < size && compare_records(heap[right], heap[smallest]) < 0)
        smallest = right;

    if (smallest != idx) {
        Record *tmp = heap[idx];
        heap[idx] = heap[smallest];
        heap[smallest] = tmp;
        heapify(heap, size, smallest);
    }
}

//Creating a heap(for replacement selection sort)
void build_heap(Record **heap, int size) {
    for (int i = size / 2 - 1; i >= 0; --i)
        heapify(heap, size, i);
}

//Create run files
int generate_runs_with_replacement_selection(FILE *input) {
    char line[LINE_LEN];
    fgets(line, LINE_LEN, input); //Skip header

    Record **heap = malloc(sizeof(Record*) * RUN_BUFFER_SIZE);
    Record **buffer = malloc(sizeof(Record*) * RUN_BUFFER_SIZE);//Records that do not fit into the run
    int buffer_len = 0, heap_size = 0, run_id = 0;

    //Read line from csv file and create records, after that add this record a heap
    while (heap_size < RUN_BUFFER_SIZE && fgets(line, LINE_LEN, input)) {//Records up to RUN_BUFFER_SIZE
        Record *rec = parse_line(line);
        if (!rec) { fprintf(stderr,"Invalid CSV data\n"); exit(1); }
        heap[heap_size++] = rec;
    }

    //For next runs
    build_heap(heap, heap_size);
    FILE *run;
    char run_name[32];

    while (heap_size > 0) {
        snprintf(run_name, sizeof(run_name), "run%d.csv", run_id);//Create new run
        run = fopen(run_name, "w");
        if(!run) { perror(run_name); exit(1); }
        fprintf(run, "uuid,university,department,score\n");

        while (heap_size > 0) {
            Record *min = heap[0];
            fprintf(run, "%s,%s,%s,%.9g\n", min->uuid, min->university, min->department, min->score);
            
            
            if (fgets(line, LINE_LEN, input)) {//Read new lines
                Record *next = parse_line(line);
                if (!next) { fprintf(stderr,"Invalid CSV data\n"); exit(1); }

                //If the new record is eligible for ranking
                if (compare_records(next, heap[0]) >= 0) {
                    heap[0] = next;
                } else {
                    buffer[buffer_len++] = next;
                    heap[0] = heap[--heap_size];
                }
            } else {
                heap[0] = heap[--heap_size];
            }
            cleanup_record(min);
            heapify(heap, heap_size, 0);//For heap feature
        }
        fclose(run);
        for (int i = 0; i < buffer_len; ++i)//Records in the buffer are loaded into the heap, a new heap is created, a new run begins.
            heap[i] = buffer[i];
        heap_size = buffer_len;
        buffer_len = 0;
        build_heap(heap, heap_size);
        run_id++;
    }
    //Memory cleaning(Clean buffer and heap)
    free(heap);
    for (int i = 0; i < buffer_len; ++i)
        cleanup_record(buffer[i]);
    free(buffer);
    return run_id;//Return the total number of runs produced
}


//Create record struct(To read data from run file during merge)
Record *read_record(FILE *fp) {
    char line[LINE_LEN];
    if (!fgets(line, LINE_LEN, fp)) return NULL;

    Record *rec = parse_line(line);
    if (!rec) { fprintf(stderr,"Invalid run record\n"); exit(1); }
    return rec;
}


//Compares two records to decide which one should come first(for N-way merge[used for run files])
int compare_run_records(RunSource *a, RunSource *b) {
    return compare_records(a->current,b->current);
}



//Takes count sequential run files, writes them to a single sequential output_file file from smallest to largest.
void merge_runs_batch(char **run_files, int count, const char *output_file) {//(count -> how many run files will be opened?)
    RunSource *sources = malloc(sizeof(RunSource) * count);
    int active = 0;

    //Open all run files and read the first records
    for (int i = 0; i < count; ++i) {
        FILE *fp = fopen(run_files[i], "r");
        if (!fp) { perror(run_files[i]); exit(1); }

        char header[LINE_LEN];
        fgets(header, LINE_LEN, fp); 

        Record *rec = read_record(fp);
        if (!rec) { fclose(fp); continue; }

        sources[active].fp = fp;
        sources[active].current = rec;
        sources[active].run_id = i;
        active++;//Increase active run files
    }

    FILE *out = fopen(output_file, "w");//output file
    if(!out) { perror(output_file); exit(1); }
    fprintf(out, "uuid,university,department,score\n");

    //Merge loop
    while (active > 0) {
        int min_idx = 0;
        for (int i = 1; i < active; ++i) {
            if (compare_run_records(&sources[i], &sources[min_idx]) < 0)//Select the record to be written
                min_idx = i;
        }

        Record *r = sources[min_idx].current;
        fprintf(out, "%s,%s,%s,%.9g\n", r->uuid, r->university, r->department, r->score);//Write this record into output file

        free(r->uuid); free(r->university); free(r->department); free(r);//Memory cleaning

        Record *next = read_record(sources[min_idx].fp);
        if (next)//If there is a new line in the file
            sources[min_idx].current = next;
        else {
            fclose(sources[min_idx].fp);//Run file is finished.
            for (int j = min_idx; j < active - 1; ++j)
                sources[j] = sources[j + 1];
            active--;//Decrease active runs
        }
    }
    fclose(out);//Close output file
    free(sources);//Memory cleaning
}

//Combiner that combines run files into a single final sequential file(batch->buffer)
void merge_all_batches_then_final(int total_runs, int batch_size, const char *final_output) {
    int batch_count = (total_runs + batch_size - 1) / batch_size;//Calculate how many batches to make
    char **temp_files = malloc(sizeof(char*) * batch_count);

    //Process batches in order
    for (int i = 0; i < batch_count; ++i) {
        int start = i * batch_size;
        int end = (i + 1) * batch_size;
        if (end > total_runs) end = total_runs;

        int actual = end - start;
        char **batch = malloc(sizeof(char*) * actual);

        for (int j = 0; j < actual; ++j) {
            batch[j] = malloc(32);
            snprintf(batch[j], 32, "run%d.csv", start + j);
        }

        char *temp_out = malloc(32);
        snprintf(temp_out, 32, "temp_merge%d.csv", i);
        merge_runs_batch(batch, actual, temp_out);//Merge the batch and write to temp_merge.csv(temporary batch file)
        temp_files[i] = temp_out;

        //Memory cleaning
        for (int j = 0; j < actual; ++j)
            free(batch[j]);
        for(int j=start;j<end;j++) { char name[32]; snprintf(name,sizeof(name),"run%d.csv",j); remove(name); }
        free(batch);
    }

    //Merge temporary batch files into final(merged.csv)
    merge_runs_batch(temp_files, batch_count, final_output);

    //Memory cleaning
    for (int i = 0; i < batch_count; ++i)
        { remove(temp_files[i]); free(temp_files[i]); }
    free(temp_files);
}


//Create a real B+ tree by connecting leaves from bottom to top
static const char *first_key(BPTreeNode *node) {
    while (!node->is_leaf) node=node->children[0];
    return node->keys[0];
}

BPTreeNode* build_internal_nodes(BPTreeNode **nodes, int n) {
    if (!n) { free(nodes); return NULL; }
    tree_height=1;
    while(n>1) {
        int groups=(n+MAX_ORDER)/(MAX_ORDER+1);
        BPTreeNode **parents=malloc((size_t)groups*sizeof(*parents));
        int offset=0;
        for(int g=0;g<groups;g++) {
            int count=n/groups+(g<n%groups);
            BPTreeNode *parent=calloc(1,sizeof(*parent));
            parent->num_keys=count-1;
            parent->keys=malloc((size_t)parent->num_keys*sizeof(char*));
            parent->children=malloc((size_t)count*sizeof(*parent->children));
            for(int j=0;j<count;j++) {
                parent->children[j]=nodes[offset++];
                if(j) parent->keys[j-1]=copy_string(first_key(parent->children[j]));
            }
            parents[g]=parent;
        }
        free(nodes);
        nodes=parents; n=groups; tree_height++;
    }
    BPTreeNode *root=nodes[0]; free(nodes); return root;
}

BPTreeNode* bulk_load_from_sorted_file(const char *filename) {
    FILE *fp=fopen(filename,"r");
    if(!fp) return NULL;
    char line[LINE_LEN];
    fgets(line,LINE_LEN,fp);
    BPTreeNode **leaves=NULL, *last=NULL;
    int n=0;
    LLNode *tail=NULL;
    while(fgets(line,LINE_LEN,fp)) {
        Record *rec=parse_line(line);
        if(!rec) { fprintf(stderr,"Invalid sorted record\n"); exit(1); }
        if(!last || strcmp(last->keys[last->num_keys-1],rec->department)) {
            if(!last || last->num_keys==MAX_ORDER) {
                BPTreeNode *leaf=calloc(1,sizeof(*leaf));
                leaf->is_leaf=true;
                leaf->keys=malloc(MAX_ORDER*sizeof(char*));
                leaf->values=malloc(MAX_ORDER*sizeof(LLNode*));
                leaf->prev=last;
                if(last) last->next=leaf;
                leaves=realloc(leaves,(n+1)*sizeof(*leaves));
                leaves[n++]=last=leaf;
            }
            last->keys[last->num_keys]=copy_string(rec->department);
            last->values[last->num_keys++]=NULL;
            tail=NULL;
        }
        LLNode *entry=malloc(sizeof(*entry));
        entry->record=rec; entry->next=NULL;
        if(tail) tail->next=entry;
        else last->values[last->num_keys-1]=entry;
        tail=entry;
    }
    fclose(fp);
    return build_internal_nodes(leaves,n);
}

//Memory cleaning(for malloc/strdup operations)
void cleanup_record(Record* r) {
    if (!r) return;
    free(r->uuid);
    free(r->university);
    free(r->department);
    free(r);
}





int main(int argc, char *argv[]) {//(argc->argument)
    if (argc != 2) {
        printf("Usage: %s <dataset.csv>\n", argv[0]);
        return 1;
    }

    int mode;
    //Menu options
    printf("Please choose a loading option:\n");
    printf(" 1 - Sequential Insertion\n");
    printf(" 2 - Bulk Loading (with external merge sort)\n");
    printf(">> ");
    if (scanf("%d", &mode)!=1) return 1;
    getchar(); //Flush newline

    if (mode != 1 && mode != 2) {
        printf("Invalid option selected.\n");
        return 1;
    }

    //Select MAX_ORDER
    printf("Please enter the B+ Tree order:\n>> ");
    if (scanf("%d", &MAX_ORDER)!=1) return 1;
    getchar(); //Flush newline

    //Order control
    if (MAX_ORDER < 2 || MAX_ORDER > 1024) {
    printf("Maximum keys must be between 2 and 1024.\n");
    return 1;
    }

    FILE *fp = fopen(argv[1], "r");
    if (!fp) {
        perror("File opening failed");
        return 1;
    }


    BPTreeNode *root = NULL;
    char line[LINE_LEN];
    fgets(line, LINE_LEN, fp);

    if (mode == 1) {
        // Sequential Insertion
        clock_t start = clock();
        while (fgets(line, LINE_LEN, fp)) {
            Record *rec = parse_line(line);
            if (!rec || !rec->department || strlen(rec->department) == 0) {
                fprintf(stderr,"Invalid CSV row\n");
                fclose(fp); free_bptree(root); return 1;
            }
            insert_sequential(&root, rec);//Add to tree one by one
        }
        fclose(fp);
        if(!root) { fprintf(stderr,"No records\n"); return 1; }
        clock_t end = clock();
        double seq_insert_time = (double)(end - start) / CLOCKS_PER_SEC;
        double seq_node_count = count_nodes(root);
        double seq_avg_seek = seq_insert_time;
        printf("Total nodes in B+ Tree: %.1f\n", seq_node_count);
        memory_usage=tree_bytes(root);
        print_metrics(mode,seq_avg_seek);//Display metric
        search(root);
        free_bptree(root);
    }else if (mode == 2) {
        //Bulk Loading
        fclose(fp);
        fp = fopen(argv[1], "r");
        if (!fp) {
            perror("File reopening failed");
            return 1;
        }

        clock_t start = clock();

        int run_count = generate_runs_with_replacement_selection(fp);
        fclose(fp);
        if(!run_count) { fprintf(stderr,"No records\n"); return 1; }
        merge_all_batches_then_final(run_count, 10, "merged.csv");
        root = bulk_load_from_sorted_file("merged.csv");
        remove("merged.csv");
        if (!root) { fprintf(stderr,"No records\n"); return 1; }
        

        clock_t end = clock();
        double bulk_insert_time = (double)(end - start) / CLOCKS_PER_SEC;
        double bulk_node_count = count_nodes(root);
        double bulk_avg_seek = bulk_insert_time;
        printf("Total nodes in B+ Tree: %.1f\n", bulk_node_count);
        memory_usage=tree_bytes(root);
        print_metrics(mode, bulk_avg_seek);//Display metric
        search(root);
        free_bptree(root);
    }
    return 0;
}


static size_t tree_bytes(BPTreeNode *node) {
    if(!node) return 0;
    size_t count=sizeof(*node)+node->num_keys*sizeof(char*);
    for(int i=0;i<node->num_keys;i++) count+=strlen(node->keys[i])+1;
    if(node->is_leaf) {
        count+=node->num_keys*sizeof(LLNode*);
        for(int i=0;i<node->num_keys;i++) for(LLNode *p=node->values[i];p;p=p->next)
            count+=sizeof(*p)+sizeof(Record)+strlen(p->record->uuid)+strlen(p->record->university)+strlen(p->record->department)+3;
    } else {
        count+=(node->num_keys+1)*sizeof(BPTreeNode*);
        for(int i=0;i<=node->num_keys;i++) count+=tree_bytes(node->children[i]);
    }
    return count;
}

//Helper function that writes metrics for main
void print_metrics(int mode, double avg_seek) {
    double memory_MB = memory_usage / (1024.0 * 1024.0);
    double seek_time_sec = avg_seek;
    if (mode == 1)
        printf("Sequential loading completed.\n");
    else
        printf("Bulk loading completed.\n");
    printf("Number of splits: %d\n", split_count);
    printf("Logical tree memory estimate: %.5f MB\n", memory_MB);
    printf("Tree height: %d\n", tree_height);
    printf("Construction CPU time: %.6f sec\n", seek_time_sec);
}

//Cleaning lists(Memory cleaning)
void free_ll_list(LLNode *head) {
    while (head) {
        LLNode *next = head->next;
        cleanup_record(head->record);
        free(head);
        head = next;
    }
}



//Cleaning Btree(Memory cleaning)
void free_bptree(BPTreeNode *node) {
    if (!node) return;

    if (node->is_leaf) {
        for (int i = 0; i < node->num_keys; ++i) {
            free(node->keys[i]);
            free_ll_list(node->values[i]);
        }
        free(node->keys);
        free(node->values);
    } else {
        if (node->children) {
            for (int i = 0; i < node->num_keys + 1; ++i) {
                if (node->children[i])
                    free_bptree(node->children[i]);
            }
            free(node->children);
        } else {
            printf("Warning: children is NULL in internal node with %d keys\n", node->num_keys);
        }
    
        for (int i = 0; i < node->num_keys; ++i)
            free(node->keys[i]);
        free(node->keys);
    }
    
    free(node);
}



