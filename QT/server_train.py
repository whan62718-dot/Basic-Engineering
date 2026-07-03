"""
Server-side single-class bird detection training script.

Supported input layout:
    split_dir/
      24_1.jpg
      24_2.jpg
      labels/
        24_1.txt
        24_2.txt

All labels are assumed to be class 0 (bird) after your earlier cleanup.
The script stages data into a temporary YOLO directory and trains with
Ultralytics. Output includes the usual `best.pt`.
"""

import argparse
import os
import shutil
import tempfile
from pathlib import Path

import yaml


IMAGE_EXTS = {".jpg", ".jpeg", ".png", ".bmp", ".webp", ".tif", ".tiff"}
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DEFAULT_CONFIG = {
    "train": os.path.join(SCRIPT_DIR, "bird"),
    "val": "",
    "model": os.path.join(SCRIPT_DIR, "yolov8s.pt"),
    "epochs": 30,
    "batch": 16,
    "imgsz": 640,
    "lr": 0.001,
    "device": "0",
    "workers": 8,
    "project": "run/train",
    "name": "bird_server",
    "exist_ok": False,
}


def parse_args():
    parser = argparse.ArgumentParser(description="Server bird detection training")
    parser.add_argument("--train", default=DEFAULT_CONFIG["train"], help="Training folder")
    parser.add_argument("--val", default=DEFAULT_CONFIG["val"], help="Validation folder")
    parser.add_argument("--model", default=DEFAULT_CONFIG["model"], help="Model, e.g. yolov8n.pt / yolov8s.pt")
    parser.add_argument("--epochs", type=int, default=DEFAULT_CONFIG["epochs"], help="Epochs")
    parser.add_argument("--batch", type=int, default=DEFAULT_CONFIG["batch"], help="Batch size")
    parser.add_argument("--imgsz", type=int, default=DEFAULT_CONFIG["imgsz"], help="Image size")
    parser.add_argument("--lr", type=float, default=DEFAULT_CONFIG["lr"], help="Learning rate")
    parser.add_argument("--device", default=DEFAULT_CONFIG["device"], help="cuda device like 0, or cpu")
    parser.add_argument("--workers", type=int, default=DEFAULT_CONFIG["workers"], help="Dataloader workers")
    parser.add_argument("--project", default=DEFAULT_CONFIG["project"], help="Output root")
    parser.add_argument("--name", default=DEFAULT_CONFIG["name"], help="Run name")
    parser.add_argument("--exist-ok", action="store_true", help="Overwrite run dir")
    return parser.parse_args()


def find_labels_dir(split_dir: str):
    labels_dir = os.path.join(split_dir, "labels")
    return labels_dir if os.path.isdir(labels_dir) else split_dir


def collect_pairs(split_dir: str):
    split_dir = os.path.abspath(split_dir)
    if not os.path.isdir(split_dir):
        raise FileNotFoundError(f"Split directory not found: {split_dir}")

    labels_dir = find_labels_dir(split_dir)
    pairs = []
    for entry in sorted(os.scandir(split_dir), key=lambda item: item.name.lower()):
        if not entry.is_file():
            continue
        if Path(entry.name).suffix.lower() not in IMAGE_EXTS:
            continue
        label_name = Path(entry.name).with_suffix(".txt").name
        label_path = os.path.join(labels_dir, label_name)
        if os.path.exists(label_path):
            pairs.append((entry.path, label_path))
    return pairs


def stage_split(src_dir: str, dst_dir: str):
    image_dir = os.path.join(dst_dir, "images")
    label_dir = os.path.join(dst_dir, "labels")
    os.makedirs(image_dir, exist_ok=True)
    os.makedirs(label_dir, exist_ok=True)

    pairs = collect_pairs(src_dir)
    if not pairs:
        raise RuntimeError(
            f"No image/label pairs found in {src_dir}. "
            f"Expected images in the root and txt files in {os.path.join(src_dir, 'labels')}."
        )

    for image_path, label_path in pairs:
        shutil.copy2(image_path, os.path.join(image_dir, os.path.basename(image_path)))
        shutil.copy2(label_path, os.path.join(label_dir, os.path.basename(label_path)))
    return len(pairs)


def build_temp_dataset(train_dir: str, val_dir: str):
    dataset_root = tempfile.mkdtemp(prefix="bird_server_dataset_")
    train_count = stage_split(train_dir, os.path.join(dataset_root, "train"))
    if val_dir:
        val_count = stage_split(val_dir, os.path.join(dataset_root, "val"))
    else:
        print("No validation folder provided, reusing train split for validation.")
        val_count = stage_split(train_dir, os.path.join(dataset_root, "val"))

    data_yaml = {
        "path": dataset_root,
        "train": "train/images",
        "val": "val/images",
        "nc": 1,
        "names": {0: "bird"},
    }
    data_yaml_path = os.path.join(dataset_root, "data.yaml")
    with open(data_yaml_path, "w", encoding="utf-8") as handle:
        yaml.dump(data_yaml, handle, allow_unicode=True, default_flow_style=False)

    return dataset_root, data_yaml_path, train_count, val_count


def normalize_model_name(name: str):
    key = name.lower().replace(".pt", "")
    mapping = {
        "yolov5s": "yolov8s.pt",
        "yolov5m": "yolov8m.pt",
        "yolov8n": "yolov8n.pt",
        "yolov8s": "yolov8s.pt",
        "yolov8m": "yolov8m.pt",
        "yolov8l": "yolov8l.pt",
        "yolov8x": "yolov8x.pt",
    }
    return mapping.get(key, name)


def main():
    args = parse_args()

    try:
        from ultralytics import YOLO
    except ImportError:
        raise SystemExit("Please install ultralytics first: pip install ultralytics")

    dataset_root = None
    try:
        dataset_root, data_yaml_path, train_count, val_count = build_temp_dataset(args.train, args.val)

        print("=" * 60)
        print("Bird detection server training")
        print("=" * 60)
        print(f"train: {args.train}")
        print(f"val: {args.val if args.val else args.train}")
        print(f"train labeled images: {train_count}")
        print(f"val labeled images: {val_count}")
        print(f"model: {args.model}")
        print(f"epochs: {args.epochs}")
        print(f"batch: {args.batch}")
        print(f"imgsz: {args.imgsz}")
        print(f"lr: {args.lr}")
        print(f"device: {args.device}")
        print("=" * 60)

        model = YOLO(normalize_model_name(args.model))
        results = model.train(
            data=data_yaml_path,
            epochs=args.epochs,
            batch=args.batch,
            imgsz=args.imgsz,
            lr0=args.lr,
            device=args.device,
            workers=args.workers,
            project=args.project,
            name=args.name,
            exist_ok=args.exist_ok,
            pretrained=True,
            verbose=True,
        )

        save_dir_obj = getattr(results, "save_dir", None)
        save_dir = str(save_dir_obj) if save_dir_obj else os.path.join(args.project, args.name)
        best_pt = os.path.join(save_dir, "weights", "best.pt")
        last_pt = os.path.join(save_dir, "weights", "last.pt")

        print("=" * 60)
        print("Training finished")
        print(f"best.pt: {best_pt}")
        print(f"last.pt: {last_pt}")
        print("=" * 60)
    finally:
        if dataset_root and os.path.isdir(dataset_root):
            shutil.rmtree(dataset_root, ignore_errors=True)


if __name__ == "__main__":
    main()
