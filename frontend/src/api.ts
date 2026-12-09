export const statuses = ['saved', 'applied', 'assessment', 'interview', 'offer', 'rejected', 'withdrawn'] as const;
export type Status = typeof statuses[number];
export interface Fields {
  companyName: string;
  jobTitle: string;
  location: string | null;
  jobUrl: string | null;
  description: string | null;
  status: Status;
}
export interface Application extends Fields {
  id: string;
  version: number;
  updatedAt: string;
  createdAt: string;
}
export interface HistoryEntry {
  id: string;
  fromStatus: Status | null;
  toStatus: Status;
  changedAt: string;
}
export interface Summary { total: number; counts: Record<Status, number> }
export interface Page { total: number; items: Application[] }
export const applications = '/applications';
export class ApiError extends Error {
  constructor(readonly status: number, message: string, readonly fields: Record<string, string> = {}) {
    super(message);
  }
}
export function api(path: string, options: RequestInit & { method: 'DELETE' }): Promise<void>;
export function api<T>(path: string, options?: RequestInit): Promise<T>;
export async function api(path: string, options: RequestInit = {}): Promise<unknown> {
  const response = await fetch('/api/v1' + path, {
    ...options,
    headers: options.body ? { 'Content-Type': 'application/json' } : undefined,
  });
  if (!response.ok) {
    const body = await response.json().catch(() => ({}));
    throw new ApiError(response.status, body.error?.message ?? 'Request failed. Please try again.', body.error?.fields);
  }
  return response.status === 204 ? undefined : response.json();
}
export function message(error: unknown) {
  return error instanceof ApiError ? error.message : 'Could not reach the application tracker. Please try again.';
}
export const label = (text: string) => text.charAt(0).toUpperCase() + text.slice(1);
export const date = (value: string) => new Date(value).toLocaleDateString(undefined, {
  year: 'numeric', month: 'short', day: 'numeric',
});

export interface Milestones {
  submitted: number;
  responded: number;
  interviewed: number;
}
export interface ApplicationAnalytics {
  totals: Milestones;
  responseRate: number | null;
  interviewRate: number | null;
  months: (Milestones & { month: string })[];
}
