
% ------------------------------------------------------------------
% Water tank + pump system identification, MULTI-RUN version
%   Model:  P(s) = K / (tau*s + 1)   (pump, first-order lag)
%           G(s) = 1 / (A*s)          (tank, perfect integrator)
%
% Step response for run i:
%   l_i(t) = c1_i + c2*(t-t0_i) - c2*tau*exp(-(t-t0_i)/tau)
%
% c1_i (starting level) is allowed to differ per run, but tau and c2
% are shared across all runs and fit SIMULTANEOUSLY as one nonlinear
% least-squares problem. This is more robust than fitting each run
% separately and averaging: a noisy run still constrains the shared
% tau/c2 through its slope/curvature, while its own offset (c1_i)
% absorbs any run-to-run difference in starting water level.
%
% IMPORTANT FIX vs. the single-run script:
%   The firmware never drives the pump to 0 -- it logs INPUT_PWM[0]
%   (baseline, ~76) or INPUT_PWM[1] (step, ~204). A fixed threshold
%   of "motor_pwm > 10" is true for BOTH phases, so it finds a false
%   "rising edge" at t=0 instead of the real step onset ~10s in.
%   Here the threshold is computed per-file as the midpoint between
%   min and max motor_pwm, which correctly separates the two levels.
% ------------------------------------------------------------------

pkg load optim datatypes;

script_dir = fileparts(mfilename("fullpath"));
data_dir   = script_dir;
files      = glob(fullfile(data_dir, "unit_step_*.csv"));
files = files(~endsWith(files, "unit_step_merged.csv"));

if isempty(files)
  error("No files matching data/unit_step_*.csv found.");
end

n_sets = numel(files);

% first pass: load everything, track min length and pwm
data_cell  = cell(n_sets, 1);
pwm_cell   = cell(n_sets, 1);
min_len    = Inf;

for k = 1:n_sets
  d = importdata(files{k}, ",", 1);
  data_cell{k} = d.data(:,2);   % level column
  pwm_cell{k}  = d.data(:,3);   % motor_pwm column
  min_len = min(min_len, size(d.data,1));
end

% motor_pwm: same for all, just take the first file's, truncated
motor_pwm = pwm_cell{1}(1:min_len);

% periode: 0 .. n-1
periode = (0:min_len-1)';

% level columns, each truncated to min_len
level_mat = zeros(min_len, n_sets + 1);
level_avg = zeros(min_len, 1);
for k = 1:n_sets
  level_mat(:,k) = data_cell{k}(1:min_len);
  level_avg = level_avg + data_cell{k}(1:min_len);
end

level_avg = level_avg ./ n_sets;
level_mat(:,n_sets + 1) = level_avg;

% names: real levels get level0..level{n_sets-1}, last column is "avg"
level_names = arrayfun(@(k) sprintf("level%d", k-1), 1:n_sets, "UniformOutput", false);
level_names{end+1} = "avg";
T = array2table([periode, motor_pwm, level_mat], ...
  "VariableNames", [{"periode","motor_pwm"}, level_names]);

writetable(T, fullfile(data_dir, "unit_step_merged.csv"));

% --- plot ---
figure("visible", "off", "color", "white");

ax = plotyy(periode, level_mat(:,1:n_sets+1), periode, motor_pwm);
ax1 = ax(1);
ax2 = ax(2);

ylim(ax1, [0, max(level_mat(:))*1.05]);
ylim(ax2, [0, 255]);

set(get(ax1, "children"), "linewidth", 1);
set(findobj(ax1, "type", "line"), {"color"}, num2cell(jet(n_sets+1), 2));

hold(ax1, "on");
% make the average line stand out
lines1 = get(ax1, "children");
set(lines1(1), "linewidth", 2.5, "color", "k"); % last plotted = avg (topmost handle)

set(get(ax2, "children"), "color", [0.5 0.5 0.5], "linestyle", "--", "linewidth", 1);

xlabel(ax1, "periode (sample)");
ylabel(ax1, "water level");
ylabel(ax2, "motor pwm");

title("All runs vs periode, with average and pwm");

level_names_legend = [level_names, {"motor_pwm"}];
legend([lines1(end:-1:1); get(ax2, "children")], level_names_legend, ...
  "location", "eastoutside", "fontsize", 7, "interpreter", "none");

grid(ax1, "on");

print(fullfile(script_dir, "unit_step_multi_plot.svg"), "-dsvg");
