#include "yolov10.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <sys/time.h>
#include <vector>
#include <set>
#include <algorithm> // 必须包含

// COCO 80 类名
static const char *coco_cls_names[] = {
    "person", "bicycle", "car", "motorbike", "aeroplane", "bus", "train", "truck", "boat", "traffic light",
    "fire hydrant", "stop sign", "parking meter", "bench", "bird", "cat", "dog", "horse", "sheep", "cow",
    "elephant", "bear", "zebra", "giraffe", "backpack", "umbrella", "handbag", "tie", "suitcase", "frisbee",
    "skis", "snowboard", "sports ball", "kite", "baseball bat", "baseball glove", "skateboard", "surfboard",
    "tennis racket", "bottle", "wine glass", "cup", "fork", "knife", "spoon", "bowl", "banana", "apple",
    "sandwich", "orange", "broccoli", "carrot", "hot dog", "pizza", "donut", "cake", "chair", "sofa",
    "pottedplant", "bed", "diningtable", "toilet", "tvmonitor", "laptop", "mouse", "remote", "keyboard",
    "cell phone", "microwave", "oven", "toaster", "sink", "refrigerator", "book", "clock", "vase", "scissors",
    "teddy bear", "hair drier", "toothbrush"};

// 辅助数学函数
static float sigmoid(float x) { return 1.0f / (1.0f + expf(-x)); }
inline static int32_t __clip(float val, float min, float max) {
    return val <= min ? (int32_t)min : (val >= max ? (int32_t)max : (int32_t)val);
}

static int8_t qnt_f32_to_affine(float f32, int32_t zp, float scale) {
    float dst_val = (f32 / scale) + zp;
    return (int8_t)__clip(dst_val, -128, 127);
}

static float deqnt_affine_to_f32(int8_t qnt, int32_t zp, float scale) {
    return ((float)qnt - (float)zp) * scale;
}

// 修复：使用 vector 替代 VLA
static void compute_dfl(float* tensor, int dfl_len, float* box){
    std::vector<float> exp_t(dfl_len);
    for (int b=0; b<4; b++){
        float exp_sum = 0;
        float acc_sum = 0;
        for (int i=0; i< dfl_len; i++){
            exp_t[i] = expf(tensor[i+b*dfl_len]);
            exp_sum += exp_t[i];
        }

        for (int i=0; i< dfl_len; i++){
            acc_sum += exp_t[i] / exp_sum * i;
        }
        box[b] = acc_sum;
    }
}

// INT8 处理核心 (增加调试打印)
static int process_i8(int8_t *box_tensor, int32_t box_zp, float box_scale,
                      int8_t *score_tensor, int32_t score_zp, float score_scale,
                      int8_t *score_sum_tensor, int32_t score_sum_zp, float score_sum_scale,
                      int grid_h, int grid_w, int stride, int dfl_len,
                      std::vector<float> &boxes,
                      std::vector<float> &objProbs,
                      std::vector<int> &classId,
                      float threshold)
{
    int validCount = 0;
    int grid_len = grid_h * grid_w;

    // 【修改 1】不再预计算 int8 阈值，因为可能溢出截断
    // int8_t score_thres_i8 = qnt_f32_to_affine(threshold, score_zp, score_scale);

    std::vector<float> before_dfl(dfl_len * 4);

    for (int i = 0; i < grid_h; i++)
    {
        for (int j = 0; j < grid_w; j++)
        {
            int offset = i* grid_w + j;
            int max_class_id = -1;

            // Score Sum 过滤 (如果能用的话，不能用就注释掉)
            // if (score_sum_tensor != nullptr) { ... }

            // 【修改 2】寻找最大类别分数
            float max_score_float = 0.0f; // 初始化为 0.0

            for (int c= 0; c< OBJ_CLASS_NUM; c++)
            {
                int score_offset = i* grid_w + j + c*grid_len;
                int8_t raw_val = score_tensor[score_offset];

                // 【关键】直接反量化成 float 再比较
                float current_conf = deqnt_affine_to_f32(raw_val, score_zp, score_scale);

                // 如果模型输出没有经过 Sigmoid (Raw Logits)，需要手动 Sigmoid
                // YOLOv5/v8/v10 有些导出配置是不带 Sigmoid 的
                // 如果发现分数都在 0.5 以下或负数，取消下面这行的注释
                // current_conf = sigmoid(current_conf);

                if (current_conf > threshold && current_conf > max_score_float)
                {
                    max_score_float = current_conf;
                    max_class_id = c;
                }
            }

            // 3. 有效目标判定
            if (max_class_id != -1)
            {
                // 调试打印
                // printf("DEBUG: Hit! Grid(%d,%d) Cls:%d Conf:%.2f\n", j, i, max_class_id, max_score_float);

                float box[4];
                int dfl_offset = offset;
                for (int k=0; k< dfl_len*4; k++){
                    before_dfl[k] = deqnt_affine_to_f32(box_tensor[dfl_offset], box_zp, box_scale);
                    dfl_offset += grid_len;
                }
                compute_dfl(before_dfl.data(), dfl_len, box);

                float x1,y1,x2,y2,w,h;
                x1 = (-box[0] + j + 0.5)*stride;
                y1 = (-box[1] + i + 0.5)*stride;
                x2 = (box[2] + j + 0.5)*stride;
                y2 = (box[3] + i + 0.5)*stride;
                w = x2 - x1;
                h = y2 - y1;

                boxes.push_back(x1);
                boxes.push_back(y1);
                boxes.push_back(w);
                boxes.push_back(h);

                objProbs.push_back(max_score_float);
                classId.push_back(max_class_id);
                validCount++;
            }
        }
    }
    return validCount;
}
// 快速排序 (逆序)
static void quick_sort_indice_inverse(std::vector<float> &input, int left, int right, std::vector<int> &indices)
{
    if (left >= right) return;
    float key = input[left];
    int key_index = indices[left];
    int low = left;
    int high = right;
    while (low < high)
    {
        while (low < high && input[high] <= key) high--;
        input[low] = input[high];
        indices[low] = indices[high];
        while (low < high && input[low] >= key) low++;
        input[high] = input[low];
        indices[high] = indices[low];
    }
    input[low] = key;
    indices[low] = key_index;
    quick_sort_indice_inverse(input, left, low - 1, indices);
    quick_sort_indice_inverse(input, low + 1, right, indices);
}

// 计算 IOU
static float CalculateOverlap(float xmin0, float ymin0, float xmax0, float ymax0, float xmin1, float ymin1, float xmax1, float ymax1) {
    float w = fmax(0.f, fmin(xmax0, xmax1) - fmax(xmin0, xmin1) + 1.0);
    float h = fmax(0.f, fmin(ymax0, ymax1) - fmax(ymin0, ymin1) + 1.0);
    float i = w * h;
    float u = (xmax0 - xmin0 + 1.0) * (ymax0 - ymin0 + 1.0) + (xmax1 - xmin1 + 1.0) * (ymax1 - ymin1 + 1.0) - i;
    return u <= 0.f ? 0.f : (i / u);
}

// 简单 NMS 实现 (虽然 YOLOv10 不强制需要，但为了解决"满屏框"问题，建议加上)
static void nms(int validCount, std::vector<float> &outputLocations, std::vector<int> &classIds, std::vector<int> &order, float threshold) {
    for (int i = 0; i < validCount; ++i) {
        if (order[i] == -1) continue;
        int n = order[i];
        for (int j = i + 1; j < validCount; ++j) {
            int m = order[j];
            if (m == -1) continue;
            if (classIds[n] != classIds[m]) continue;

            float xmin0 = outputLocations[n * 4 + 0];
            float ymin0 = outputLocations[n * 4 + 1];
            float xmax0 = outputLocations[n * 4 + 0] + outputLocations[n * 4 + 2];
            float ymax0 = outputLocations[n * 4 + 1] + outputLocations[n * 4 + 3];

            float xmin1 = outputLocations[m * 4 + 0];
            float ymin1 = outputLocations[m * 4 + 1];
            float xmax1 = outputLocations[m * 4 + 0] + outputLocations[m * 4 + 2];
            float ymax1 = outputLocations[m * 4 + 1] + outputLocations[m * 4 + 3];

            float iou = CalculateOverlap(xmin0, ymin0, xmax0, ymax0, xmin1, ymin1, xmax1, ymax1);

            if (iou > threshold) {
                order[j] = -1; // 抑制掉重叠的框
            }
        }
    }
}

int init_post_process() { return 0; }
void deinit_post_process() {}

char *coco_cls_to_name(int cls_id) {
    if (cls_id < 0 || cls_id >= OBJ_CLASS_NUM) return (char*)"null";
    return (char*)coco_cls_names[cls_id];
}

int post_process(rknn_app_context_t *app_ctx, void *outputs, letterbox_t *letter_box, float conf_threshold, float nms_threshold, object_detect_result_list *od_results)
{
    rknn_output *_outputs = (rknn_output *)outputs;
    std::vector<float> filterBoxes;
    std::vector<float> objProbs;
    std::vector<int> classId;
    int validCount = 0;
    int model_in_h = app_ctx->model_height;

    memset(od_results, 0, sizeof(object_detect_result_list));

    int dfl_len = app_ctx->output_attrs[0].dims[1] / 4;
    int output_per_branch = app_ctx->io_num.n_output / 3;

    for (int i = 0; i < 3; i++)
    {
        void *score_sum = nullptr;
        int32_t score_sum_zp = 0;
        float score_sum_scale = 1.0;

        if (output_per_branch == 3){
            score_sum = _outputs[i*output_per_branch + 2].buf;
            score_sum_zp = app_ctx->output_attrs[i*output_per_branch + 2].zp;
            score_sum_scale = app_ctx->output_attrs[i*output_per_branch + 2].scale;
        }

        int box_idx = i * output_per_branch;
        int score_idx = i * output_per_branch + 1;

        int grid_h = app_ctx->output_attrs[box_idx].dims[2];
        int grid_w = app_ctx->output_attrs[box_idx].dims[3];
        int stride = model_in_h / grid_h;

        if (app_ctx->is_quant)
        {
            validCount += process_i8((int8_t *)_outputs[box_idx].buf, app_ctx->output_attrs[box_idx].zp, app_ctx->output_attrs[box_idx].scale,
                                     (int8_t *)_outputs[score_idx].buf, app_ctx->output_attrs[score_idx].zp, app_ctx->output_attrs[score_idx].scale,
                                     (int8_t *)score_sum, score_sum_zp, score_sum_scale,
                                     grid_h, grid_w, stride, dfl_len,
                                     filterBoxes, objProbs, classId, conf_threshold);
        }
    }

    if (validCount <= 0) return 0;

    // 1. 排序
    std::vector<int> indexArray(validCount);
    for (int i = 0; i < validCount; ++i) indexArray[i] = i;
    quick_sort_indice_inverse(objProbs, 0, validCount - 1, indexArray);

    // 2. 强力去重 (NMS)
    // 即使 YOLOv10 是 NMS-Free，但如果满屏框，说明模型收敛不好或者参数有问题，手动 NMS 可以临时解决视觉污染
    nms(validCount, filterBoxes, classId, indexArray, nms_threshold);

    // 3. 输出结果
    int last_count = 0;
    od_results->count = 0;

    for (int i = 0; i < validCount; ++i)
    {
        int n = indexArray[i];
        if (n == -1 || last_count >= OBJ_NUMB_MAX_SIZE) continue;

        // 坐标还原
        float x1 = filterBoxes[n * 4 + 0] - letter_box->x_pad;
        float y1 = filterBoxes[n * 4 + 1] - letter_box->y_pad;
        float x2 = x1 + filterBoxes[n * 4 + 2];
        float y2 = y1 + filterBoxes[n * 4 + 3];
        
        od_results->results[last_count].box.left = (int)(std::max(0.0f, x1) / letter_box->scale);
        od_results->results[last_count].box.top = (int)(std::max(0.0f, y1) / letter_box->scale);
        od_results->results[last_count].box.right = (int)(x2 / letter_box->scale);
        od_results->results[last_count].box.bottom = (int)(y2 / letter_box->scale);
        
        od_results->results[last_count].prop = objProbs[n];
        od_results->results[last_count].cls_id = classId[n];
        
        last_count++;
    }
    od_results->count = last_count;
    return 0;
}