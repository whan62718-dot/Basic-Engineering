"""
Detection training script for the Qt desktop app.

Supported split layout:
    split_dir/
      image1.jpg
      image2.jpg
      labels/
        image1.txt
        image2.txt

The script stages that layout into a temporary YOLO dataset structure and then
launches Ultralytics detection training for a single class: bird.
"""

import argparse
import os
import shutil
import sys
import tempfile
from pathlib import Path

import yaml


sys.stdout.reconfigure(encoding="utf-8", errors="replace")
sys.stderr.reconfigure(encoding="utf-8", errors="replace")

IMAGE_EXTS = {".jpg", ".jpeg", ".png", ".bmp", ".webp", ".tif", ".tiff"}
CLASS_NAMES = {0: "bird"}


def parse_args():
    parser = argparse.ArgumentParser(description="Bird detection training")
    parser.add_argument("--train_path", type=str, default="", help="Training split directory")
    parser.add_argument("--val_path", type=str, default="", help="Validation split directory")
    parser.add_argument("--model", type=str, default="YOLOv8n", help="Model preset")
    parser.add_argument("--epochs", type=int, default=20, help="Epoch count")
    parser.add_argument("--batch", type=int, default=16, help="Batch size")
    parser.add_argument("--batch_size", type=int, default=16, help="Batch size")
    parser.add_argument("--imgsz", type=int, default=640, help="Input image size")
    parser.add_argument("--img_size", type=int, default=640, help="Input image size")
    parser.add_argument("--lr", type=float, default=0.001, help="Learning rate")
    parser.add_argument("--project", type=str, default="runs/train", help="Output root")
    parser.add_argument("--name", type=str, default="exp", help="Run name")
    parser.add_argument("--device", type=str, default="cpu", help="cpu / cuda")
    parser.add_argument("--workers", type=int, default=4, help="Data loader workers")
    parser.add_argument("--exist_ok", action="store_true", help="Allow overwrite")
    return parser.parse_args()


def log(message: str):
    print(message, flush=True)


def progress(value: int):
    print(f"PROGRESS:{value}", flush=True)


def epoch_info(cur: int, total: int):
    print(f"EPOCH:{cur}/{total}", flush=True)


def losses_info(box_loss: float, cls_loss: float, dfl_loss: float):
    print(f"LOSSES:{box_loss:.4f}:{cls_loss:.4f}:{dfl_loss:.4f}", flush=True)


def lr_info(value: float):
    print(f"LR:{value:.6f}", flush=True)


def metrics_info(map50: float, map50_95: float):
    print(f"METRICS:{map50:.4f}:{map50_95:.4f}", flush=True)


def train_done():
    print("TRAIN_DONE", flush=True)


def train_error(reason: str):
    print(f"TRAIN_ERROR:{reason}", flush=True)


def best_model(path: str):
    print(f"BEST_MODEL:{path}", flush=True)


def check_dependencies():
    required = {
        "ultralytics": "pip install ultralytics",
        "torch": "pip install torch",
        "torchvision": "pip install torchvision",
    }
    missing = []
    for lib, install_cmd in required.items():
        try:
            __import__(lib)
        except ImportError:
            missing.append((lib, install_cmd))

    if missing:
        for lib, cmd in missing:
            log(f"Missing dependency: {lib}")
            log(f"Install with: {cmd}")
        return False
    return True


def model_mapping(model_name: str):
    key = model_name.lower().replace(".pt", "")
    mapping = {
        "yolov5s": "yolov8s.pt",
        "yolov5m": "yolov8m.pt",
        "yolov8n": "yolov8n.pt",
        "yolov8s": "yolov8s.pt",
        "yolov8m": "yolov8m.pt",
        "yolov8l": "yolov8l.pt",
        "yolov8x": "yolov8x.pt",
    }
    return mapping.get(key, model_name)


def find_labels_dir(split_dir: str):
    direct = os.path.join(split_dir, "labels")
    if os.path.isdir(direct):
        return direct
    return split_dir


def collect_labeled_pairs(split_dir: str):
    split_dir = os.path.abspath(split_dir)
    if not os.path.isdir(split_dir):
        raise FileNotFoundError(f"Split directory not found: {split_dir}")

    labels_dir = find_labels_dir(split_dir)
    pairs = []
    class_ids = set()

    for entry in sorted(os.scandir(split_dir), key=lambda item: item.name.lower()):
        if not entry.is_file():
            continue
        suffix = Path(entry.name).suffix.lower()
        if suffix not in IMAGE_EXTS:
            continue

        label_name = Path(entry.name).with_suffix(".txt").name
        label_path = os.path.join(labels_dir, label_name)
        if not os.path.exists(label_path):
            continue

        pairs.append((entry.path, label_path))
        with open(label_path, "r", encoding="utf-8", errors="ignore") as handle:
            for line in handle:
                parts = line.strip().split()
                if not parts:
                    continue
                try:
                    class_ids.add(int(parts[0]))
                except Exception:
                    pass

    return pairs, class_ids


def stage_split(src_dir: str, dst_dir: str):
    images_dir = os.path.join(dst_dir, "images")
    labels_dir = os.path.join(dst_dir, "labels")
    os.makedirs(images_dir, exist_ok=True)
    os.makedirs(labels_dir, exist_ok=True)

    pairs, class_ids = collect_labeled_pairs(src_dir)
    if not pairs:
        raise RuntimeError(
            "No labeled images found.\n"
            f"Expected images in: {src_dir}\n"
            f"Expected txt labels in: {os.path.join(src_dir, 'labels')}"
        )

    for image_path, label_path in pairs:
        shutil.copy2(image_path, os.path.join(images_dir, os.path.basename(image_path)))
        shutil.copy2(label_path, os.path.join(labels_dir, os.path.basename(label_path)))

    return pairs, class_ids


def build_dataset_root(train_path: str, val_path: str):
    dataset_root = tempfile.mkdtemp(prefix="qt_det_dataset_")
    train_pairs, train_class_ids = stage_split(train_path, os.path.join(dataset_root, "train"))

    if val_path:
        val_pairs, val_class_ids = stage_split(val_path, os.path.join(dataset_root, "val"))
    else:
        log("Warning: validation split not provided, reusing the training split for validation.")
        val_pairs, val_class_ids = stage_split(train_path, os.path.join(dataset_root, "val"))

    class_ids = train_class_ids | val_class_ids
    if class_ids and class_ids != {0}:
        log(f"Detected class ids in labels: {sorted(class_ids)}")
        log("Training will still use a single class named bird.")

    data_yaml = {
        "path": dataset_root,
        "train": "train/images",
        "val": "val/images",
        "nc": 1,
        "names": CLASS_NAMES,
    }
    data_yaml_path = os.path.join(dataset_root, "data.yaml")
    with open(data_yaml_path, "w", encoding="utf-8") as handle:
        yaml.dump(data_yaml, handle, allow_unicode=True, default_flow_style=False)

    return dataset_root, data_yaml_path, len(train_pairs), len(val_pairs)


class QtCallback:
    def __init__(self, epochs: int):
        self.epochs = epochs
        self.current_epoch = 0

    def on_train_epoch_start(self, trainer):
        self.current_epoch += 1
        epoch_info(self.current_epoch, self.epochs)
        progress(int((self.current_epoch - 1) * 100 / max(self.epochs, 1)))
        print("EPOCH_PROGRESS:0", flush=True)

    def on_train_batch_end(self, trainer):
        try:
            total_batches = getattr(trainer, "nb", None)
            batch_index = getattr(trainer, "batch_i", None)
            if total_batches and batch_index is not None:
                pct = int((batch_index + 1) * 100 / max(total_batches, 1))
                print(f"EPOCH_PROGRESS:{pct}", flush=True)
        except Exception:
            pass

    def on_train_epoch_end(self, trainer):
        try:
            loss_items = getattr(trainer, "loss_items", None)
            if loss_items is not None:
                if hasattr(loss_items, "detach"):
                    loss_items = loss_items.detach().cpu().flatten().tolist()
                else:
                    loss_items = list(loss_items)
                if len(loss_items) >= 3:
                    losses_info(float(loss_items[0]), float(loss_items[1]), float(loss_items[2]))

            optimizer = getattr(trainer, "optimizer", None)
            if optimizer and optimizer.param_groups:
                lr_info(float(optimizer.param_groups[0].get("lr", 0.0)))
        except Exception:
            pass

        print("EPOCH_PROGRESS:100", flush=True)
        progress(int(self.current_epoch * 100 / max(self.epochs, 1)))

    def on_val_end(self, validator):
        try:
            metrics = getattr(validator, "metrics", None)
            if metrics is None:
                return

            map50 = getattr(metrics, "map50", None)
            map50_95 = getattr(metrics, "map", None)
            if map50 is None:
                results_dict = getattr(metrics, "results_dict", {}) or {}
                map50 = results_dict.get("metrics/mAP50(B)", results_dict.get("mAP50", 0.0))
                map50_95 = results_dict.get("metrics/mAP50-95(B)", results_dict.get("mAP50-95", 0.0))

            metrics_info(float(map50), float(map50_95))
            print(f"MAP:{float(map50):.4f}", flush=True)
        except Exception:
            pass


def main():
    args = parse_args()
    train_path = args.train_path.strip()
    val_path = args.val_path.strip()
    batch_size = args.batch_size if args.batch_size != 16 else args.batch
    img_size = args.img_size if args.img_size != 640 else args.imgsz

    if not train_path:
        train_error("Missing --train_path. Please select the folder that contains images and a labels subfolder.")
        return
    if not os.path.isdir(train_path):
        train_error(f"Training split directory does not exist: {train_path}")
        return
    if val_path and not os.path.isdir(val_path):
        train_error(f"Validation split directory does not exist: {val_path}")
        return

    if not check_dependencies():
        train_error("Missing required Python dependencies.")
        return

    dataset_root = None
    try:
        dataset_root, data_yaml_path, train_count, val_count = build_dataset_root(train_path, val_path)
    except Exception as exc:
        train_error(str(exc))
        return

    log("=" * 60)
    log("Bird detection training")
    log("=" * 60)
    log(f"Train split: {train_path}")
    log(f"Validation split: {val_path if val_path else train_path}")
    log(f"Train labeled images: {train_count}")
    log(f"Validation labeled images: {val_count}")
    log(f"Classes: {list(CLASS_NAMES.values())}")
    log(f"Model: {args.model}")
    log(f"Epochs: {args.epochs}")
    log(f"Batch size: {batch_size}")
    log(f"Image size: {img_size}")
    log(f"Learning rate: {args.lr}")
    log(f"Device: {args.device}")
    log("=" * 60)

    try:
        from ultralytics import YOLO

        model_name = model_mapping(args.model)
        log(f"Resolved model: {model_name}")
        model = YOLO(model_name)

        callback = QtCallback(args.epochs)
        model.add_callback("on_train_epoch_start", callback.on_train_epoch_start)
        model.add_callback("on_train_batch_end", callback.on_train_batch_end)
        model.add_callback("on_train_epoch_end", callback.on_train_epoch_end)
        model.add_callback("on_val_end", callback.on_val_end)

        train_args = {
            "data": data_yaml_path,
            "epochs": args.epochs,
            "batch": batch_size,
            "imgsz": img_size,
            "lr0": args.lr,
            "project": args.project,
            "name": args.name,
            "device": args.device,
            "workers": args.workers,
            "exist_ok": args.exist_ok,
            "pretrained": True,
            "verbose": True,
        }

        results = model.train(**train_args)

        save_dir_obj = getattr(results, "save_dir", None)
        save_dir = str(save_dir_obj) if save_dir_obj else os.path.join(args.project, args.name)
        weights_dir = os.path.join(save_dir, "weights")
        best_pt = os.path.join(weights_dir, "best.pt")

        if os.path.exists(best_pt):
            best_model(best_pt)
            log(f"Best model: {best_pt}")

        results_dict = getattr(results, "results_dict", {}) or {}
        map50 = float(results_dict.get("metrics/mAP50(B)", results_dict.get("mAP50", 0.0)))
        map50_95 = float(results_dict.get("metrics/mAP50-95(B)", results_dict.get("mAP50-95", 0.0)))
        log(f"Final mAP50: {map50:.4f}")
        log(f"Final mAP50-95: {map50_95:.4f}")
        log("=" * 60)
        train_done()
    except KeyboardInterrupt:
        train_error("Training interrupted by user.")
    except Exception as exc:
        import traceback

        log(f"Training failed: {exc}")
        log(traceback.format_exc())
        train_error(str(exc))
    finally:
        if dataset_root and os.path.isdir(dataset_root):
            shutil.rmtree(dataset_root, ignore_errors=True)


if __name__ == "__main__":
    main()
