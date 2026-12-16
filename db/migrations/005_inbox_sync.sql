-- Old checkpoints and page tokens belong to a whole-mailbox scan.
-- Keep matches until an Inbox scan can confirm which messages remain.
UPDATE gmail_connection SET history_id = '', snapshot_id = '', page_token = '';
UPDATE gmail_messages SET seen_in_scan = false WHERE seen_in_scan;
