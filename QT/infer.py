"""
ONNX detection inference script for the Qt desktop app.
"""

import argparse
import json
import os
import sys
import time

import numpy as np


sys.stdout.reconfigure(encoding="utf-8", errors="replace")
sys.stderr.reconfigure(encoding="utf-8", errors="replace")


def parse_args():
    parser = argparse.ArgumentParser(description="Bird detection ONNX inference")
    parser.add_argument("--model_path", type=str, required=True, help="ONNX model path")
    parser.add_argument("--image_path", type=str, required=True, help="Image path")
    parser.add_argument("--img_size", type=int, default=640, help="Input size")
    parser.add_argument("--conf_thres", type=float, default=0.25, help="Confidence threshold")
    parser.add_argument("--iou_thres", type=float, default=0.45, help="NMS IoU threshold")
    parser.add_argument("--device", type=str, default="cpu", help="cpu / cuda")
    parser.add_argument("--classes_path", type=str, default="", help="Optional class names file")
    parser.add_argument("--result_json", type=str, default="", help="Optional result JSON path")
    parser.add_argument("--output_image", type=str, default="", help="Optional output image path")
    return parser.parse_args()


def log(message: str):
    print(f"[infer] {message}", file=sys.stderr, flush=True)


class NumpyEncoder(json.JSONEncoder):
    def default(self, obj):
        if isinstance(obj, (np.integer,)):
            return int(obj)
        if isinstance(obj, (np.floating,)):
            return float(obj)
        if isinstance(obj, np.ndarray):
            return obj.tolist()
        return super().default(obj)


def output_result(result: dict):
    print(json.dumps(result, ensure_ascii=False, cls=NumpyEncoder), flush=True)


try:
    import onnxruntime as ort

    ORT_AVAILABLE = True
except ImportError:
    ORT_AVAILABLE = False

try:
    import cv2

    CV2_AVAILABLE = True
except ImportError:
    CV2_AVAILABLE = False

try:
    from PIL import Image, ImageDraw, ImageFont

    PIL_AVAILABLE = True
except ImportError:
    PIL_AVAILABLE = False


def load_class_names(classes_path: str):
    if classes_path and os.path.exists(classes_path):
        with open(classes_path, "r", encoding="utf-8") as handle:
            names = [line.strip() for line in handle if line.strip()]
        if names:
            return names
    return ["bird"]


def letterbox(img, new_shape=(640, 640), color=(114, 114, 114)):
    shape = img.shape[:2]
    ratio = min(new_shape[0] / shape[0], new_shape[1] / shape[1])
    new_unpad = (int(round(shape[1] * ratio)), int(round(shape[0] * ratio)))
    dw = new_shape[1] - new_unpad[0]
    dh = new_shape[0] - new_unpad[1]
    dw /= 2
    dh /= 2

    if shape[::-1] != new_unpad:
        img = cv2.resize(img, new_unpad, interpolation=cv2.INTER_LINEAR)

    top = int(round(dh - 0.1))
    bottom = int(round(dh + 0.1))
    left = int(round(dw - 0.1))
    right = int(round(dw + 0.1))
    img = cv2.copyMakeBorder(img, top, bottom, left, right, cv2.BORDER_CONSTANT, value=color)
    return img, ratio, (dw, dh)


def xywh2xyxy(boxes):
    converted = np.copy(boxes)
    converted[..., 0] = boxes[..., 0] - boxes[..., 2] / 2
    converted[..., 1] = boxes[..., 1] - boxes[..., 3] / 2
    converted[..., 2] = boxes[..., 0] + boxes[..., 2] / 2
    converted[..., 3] = boxes[..., 1] + boxes[..., 3] / 2
    return converted


def compute_iou(box, boxes):
    inter_x1 = np.maximum(box[0], boxes[:, 0])
    inter_y1 = np.maximum(box[1], boxes[:, 1])
    inter_x2 = np.minimum(box[2], boxes[:, 2])
    inter_y2 = np.minimum(box[3], boxes[:, 3])

    inter = np.maximum(0, inter_x2 - inter_x1) * np.maximum(0, inter_y2 - inter_y1)
    area1 = (box[2] - box[0]) * (box[3] - box[1])
    area2 = (boxes[:, 2] - boxes[:, 0]) * (boxes[:, 3] - boxes[:, 1])
    return inter / (area1 + area2 - inter + 1e-9)


def nms(boxes, scores, iou_thres):
    if len(boxes) == 0:
        return []

    order = scores.argsort()[::-1]
    keep = []
    while order.size > 0:
        i = order[0]
        keep.append(i)
        if order.size == 1:
            break
        ious = compute_iou(boxes[i], boxes[order[1:]])
        remaining = np.where(ious < iou_thres)[0]
        order = order[remaining + 1]
    return keep


def draw_detections(image_path: str, detections: list, output_path: str):
    if not output_path or not PIL_AVAILABLE:
        return False

    try:
        image = Image.open(image_path).convert("RGB")
        draw = ImageDraw.Draw(image)
        try:
            font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 18)
        except Exception:
            font = ImageFont.load_default()

        for det in detections:
            x, y, w, h = det["bbox"]
            draw.rectangle([x, y, x + w, y + h], outline=(255, 0, 0), width=3)
            label = f"{det['class_name']} {det['confidence'] * 100:.1f}%"
            bbox = draw.textbbox((0, 0), label, font=font)
            tw = bbox[2] - bbox[0]
            th = bbox[3] - bbox[1]
            draw.rectangle([x, max(0, y - th - 6), x + tw + 6, y], fill=(255, 0, 0))
            draw.text((x + 3, max(0, y - th - 3)), label, fill=(255, 255, 255), font=font)

        image.save(output_path)
        return True
    except Exception as exc:
        log(f"Failed to draw detections: {exc}")
        return False


def resolve_input_dtype(input_meta):
    input_type = str(getattr(input_meta, "type", "")).lower()
    if "float16" in input_type:
        return np.float16
    if "float" in input_type:
        return np.float32
    if "uint8" in input_type:
        return np.uint8
    return np.float32


def safe_round(value, digits=6):
    value = float(value)
    if not np.isfinite(value):
        return 0.0
    return round(value, digits)


def run_inference_onnx(model_path: str, image_path: str, img_size: int, conf_thres: float, iou_thres: float, class_names, device: str):
    if not ORT_AVAILABLE:
        raise RuntimeError("onnxruntime is not installed.")
    if not CV2_AVAILABLE:
        raise RuntimeError("opencv-python is not installed.")

    providers = ["CPUExecutionProvider"]
    if device.lower() == "cuda":
        providers = ["CUDAExecutionProvider", "CPUExecutionProvider"]

    session = ort.InferenceSession(model_path, providers=providers)
    input_meta = session.get_inputs()[0]
    output_names = [item.name for item in session.get_outputs()]

    image_bgr = cv2.imread(image_path)
    if image_bgr is None:
        raise RuntimeError(f"Unable to read image: {image_path}")

    image_h, image_w = image_bgr.shape[:2]
    image_rgb = cv2.cvtColor(image_bgr, cv2.COLOR_BGR2RGB)
    image_resized, ratio, pad = letterbox(image_rgb, (img_size, img_size))
    input_dtype = resolve_input_dtype(input_meta)
    log(f"Model input type: {input_meta.type}")
    if input_dtype == np.uint8:
        image_input = image_resized.astype(np.uint8)
    else:
        image_input = image_resized.astype(np.float32) / 255.0
        image_input = image_input.astype(input_dtype)
    image_input = np.transpose(image_input, (2, 0, 1))
    image_input = np.expand_dims(image_input, axis=0)

    start_time = time.time()
    outputs = session.run(output_names, {input_meta.name: image_input})
    inference_time_ms = (time.time() - start_time) * 1000.0

    pred = outputs[0]
    if len(pred.shape) == 3:
        pred = np.transpose(pred, (0, 2, 1))
    elif len(pred.shape) == 4:
        pred = pred.reshape(pred.shape[0], -1, pred.shape[-1])
    pred = pred[0]

    num_cols = pred.shape[1]
    if num_cols < 5:
        raise RuntimeError(f"Unexpected ONNX output shape: {pred.shape}")

    boxes = xywh2xyxy(pred[:, :4])
    class_scores = pred[:, 4:]
    if class_scores.ndim == 1:
        class_scores = class_scores[:, None]

    scores = class_scores.max(axis=1)
    class_ids = class_scores.argmax(axis=1)
    keep_mask = scores >= conf_thres

    boxes = boxes[keep_mask]
    scores = scores[keep_mask]
    class_ids = class_ids[keep_mask]

    if len(boxes) == 0:
        detections = []
    else:
        boxes[:, [0, 2]] = (boxes[:, [0, 2]] - pad[0]) / ratio
        boxes[:, [1, 3]] = (boxes[:, [1, 3]] - pad[1]) / ratio
        valid_mask = np.isfinite(boxes).all(axis=1) & np.isfinite(scores) & np.isfinite(class_ids)
        boxes = boxes[valid_mask]
        scores = scores[valid_mask]
        class_ids = class_ids[valid_mask]

        if len(boxes) == 0:
            detections = []
            return {
                "success": True,
                "image_path": image_path,
                "image_w": image_w,
                "image_h": image_h,
                "inference_time_ms": round(inference_time_ms, 2),
                "detections": detections,
            }

        boxes[:, [0, 2]] = np.clip(boxes[:, [0, 2]], 0, image_w)
        boxes[:, [1, 3]] = np.clip(boxes[:, [1, 3]], 0, image_h)

        keep_indices = nms(boxes, scores, iou_thres)
        detections = []
        for index in keep_indices:
            x1, y1, x2, y2 = boxes[index]
            if not np.isfinite([x1, y1, x2, y2, scores[index]]).all():
                continue
            cls_id = int(class_ids[index])
            cls_name = class_names[cls_id] if cls_id < len(class_names) else f"class_{cls_id}"
            bw = max(0.0, x2 - x1)
            bh = max(0.0, y2 - y1)
            detections.append(
                {
                    "class_id": cls_id,
                    "class_name": cls_name,
                    "confidence": safe_round(scores[index], 4),
                    "bbox": [int(max(0.0, x1)), int(max(0.0, y1)), int(bw), int(bh)],
                    "bbox_norm": [
                        safe_round((x1 + x2) / 2 / max(image_w, 1), 6),
                        safe_round((y1 + y2) / 2 / max(image_h, 1), 6),
                        safe_round(bw / max(image_w, 1), 6),
                        safe_round(bh / max(image_h, 1), 6),
                    ],
                }
            )

    return {
        "success": True,
        "image_path": image_path,
        "image_w": image_w,
        "image_h": image_h,
        "inference_time_ms": round(inference_time_ms, 2),
        "detections": detections,
    }


def main():
    args = parse_args()

    if not os.path.exists(args.model_path):
        output_result({"success": False, "error": f"Model file not found: {args.model_path}"})
        return
    if not os.path.exists(args.image_path):
        output_result({"success": False, "error": f"Image file not found: {args.image_path}"})
        return

    class_names = load_class_names(args.classes_path)

    try:
        result = run_inference_onnx(
            args.model_path,
            args.image_path,
            args.img_size,
            args.conf_thres,
            args.iou_thres,
            class_names,
            args.device,
        )

        if args.output_image and result.get("success"):
            draw_detections(args.image_path, result.get("detections", []), args.output_image)

        output_result(result)

        if args.result_json:
            os.makedirs(os.path.dirname(args.result_json) or ".", exist_ok=True)
            with open(args.result_json, "w", encoding="utf-8") as handle:
                json.dump(result, handle, ensure_ascii=False, indent=2, cls=NumpyEncoder)
    except Exception as exc:
        import traceback

        log(str(exc))
        log(traceback.format_exc())
        output_result({"success": False, "error": str(exc)})


if __name__ == "__main__":
    main()
