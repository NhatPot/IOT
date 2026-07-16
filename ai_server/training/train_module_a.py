"""Train only Module A from DS1."""

try:
    from .train_all import ensure_dirs, train_module_a
except ImportError:  # Allow: python ai_server/training/train_module_a.py
    from train_all import ensure_dirs, train_module_a


if __name__ == "__main__":
    ensure_dirs()
    train_module_a()
    print("Module A training complete")

